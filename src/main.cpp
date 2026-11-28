// Hyperbolic: one program, three games.
//
//   Hyperbolic                    the picker; it starts the chosen game as a
//                                 second Hyperbolic process and comes back when
//                                 that game is closed
//   Hyperbolic --play <id>        one game: its launcher page, then the game
//   Hyperbolic --game <rom>       straight into whichever game that ROM is
//                                 (identified by SHA-1), with the saved settings
//   Hyperbolic --prepare --game <rom>   build that game's code, no window
//
// Each game runs in its own process, and its recompiled code is a module built
// on the player's PC from their own ROM (src/game_build.h): the three games are
// never linked into one program, and Hyperbolic itself carries none of them.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "boxart.h"
#include "build_screen.h"
#include "game_build.h"
#include "game_module.h"
#include "games.h"
#include "launch_checks.h"
#include "picker.h"
#include "runtime.h"
#include "host_window.h"
#if defined(HYPERBOLIC_HQX)
#include "hq2x_filter.h"
#endif

#if defined(GBAGAME_RECOMP_UI)
#define SDL_MAIN_HANDLED   // main() below is the program's own
#include <SDL.h>
#include "game_launcher_boot.h"
#include "recomp_runtime_ui.h"
#endif

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace fs = std::filesystem;

namespace {

void print_usage() {
    std::printf("Hyperbolic [--play <game>] [--game <rom>] [--no-launcher] [--bios <path>]\n"
                "  (no arguments)   the game picker\n"
                "  --play <game>    one game: log, log2 or buu\n"
                "  --game <rom>     start straight into the game this ROM belongs to\n"
                "  --prepare --game <rom>   build the game from this ROM without a window,\n"
                "                   printing progress lines, and exit\n"
                "  --list-games     print the supported games and their ROM SHA-1s\n");
}

// Removes "<flag> <value>" or "<flag>=<value>" from args and returns the value.
std::string take_value_arg(std::vector<std::string>& args, const char* flag) {
    const std::string eq = std::string(flag) + "=";
    for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == flag && i + 1 < args.size()) {
            std::string value = args[i + 1];
            args.erase(args.begin() + static_cast<std::ptrdiff_t>(i),
                       args.begin() + static_cast<std::ptrdiff_t>(i + 2));
            return value;
        }
        if (args[i].rfind(eq, 0) == 0) {
            std::string value = args[i].substr(eq.size());
            args.erase(args.begin() + static_cast<std::ptrdiff_t>(i));
            return value;
        }
    }
    return {};
}

bool take_flag(std::vector<std::string>& args, const char* flag) {
    for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == flag) {
            args.erase(args.begin() + static_cast<std::ptrdiff_t>(i));
            return true;
        }
    }
    return false;
}

bool has_arg(const std::vector<std::string>& args, const char* prefix) {
    for (size_t i = 1; i < args.size(); ++i)
        if (args[i].rfind(prefix, 0) == 0) return true;
    return false;
}

std::string path_string(const fs::path& p) {
    const auto u8 = p.u8string();
    return std::string(u8.begin(), u8.end());
}

// This program's own path and folder.
std::string self_path(const char* argv0) {
#if defined(_WIN32)
    wchar_t buf[32768];
    const DWORD n = GetModuleFileNameW(nullptr, buf, 32768);
    if (n > 0 && n < 32768) return path_string(fs::path(std::wstring(buf, n)));
#else
    std::error_code ec;
    const fs::path exe = fs::read_symlink("/proc/self/exe", ec);
    if (!ec) return path_string(exe);
#endif
    std::error_code ec2;
    return path_string(fs::absolute(argv0 ? argv0 : "Hyperbolic", ec2));
}

// Starts this program again with `args` and waits for it. Returns its exit
// code, or -1 when it could not start.
int run_self(const std::string& exe, const std::vector<std::string>& args) {
#if defined(_WIN32)
    std::wstring cmd = L"\"" + fs::u8path(exe).wstring() + L"\"";
    for (const auto& a : args) {
        // Arguments here are ids and flags Hyperbolic made itself: no quotes inside.
        cmd += L" \"" + fs::u8path(a).wstring() + L"\"";
    }
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(0);
    if (!CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi))
        return -1;
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 1;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return static_cast<int>(code);
#else
    std::vector<char*> argv;
    argv.push_back(const_cast<char*>(exe.c_str()));
    for (const auto& a : args) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);
    pid_t pid = 0;
    if (posix_spawn(&pid, exe.c_str(), nullptr, nullptr, argv.data(), environ) != 0) return -1;
    int status = 0;
    while (waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) return -1;
    }
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
#endif
}

// ---- building and loading a game's module -----------------------------------

struct NativeCodeContext {
    std::string exe_dir;
    const HbGame* game = nullptr;
    bool windowed = true;   // false for --no-window and other scripted runs: no message boxes
};

// Builds what is missing, behind the build window or (headless) as progress
// lines. `bios` is empty when no BIOS module is wanted.
bool build_missing(const HbBuildPaths& paths, const HbGame& game, const std::string& rom,
                   const std::string& rom_sha1, const std::string& bios, const std::string& bios_sha1,
                   const HbProgress& progress, std::string* error) {
    const bool need_cart = !hb_module_current(paths, HbModule::Cart, rom_sha1);
    const bool need_bios = !bios.empty() && !hb_module_current(paths, HbModule::Bios, bios_sha1);
    // The cart takes most of the time; the BIOS is small.
    const float split = need_cart && need_bios ? 0.9f : (need_cart ? 1.0f : 0.0f);
    auto part = [&progress](float from, float to) -> HbProgress {
        return [&progress, from, to](float f, const std::string& text) {
            if (progress) progress(from + (to - from) * f, text);
        };
    };
    (void)game;
    if (need_cart &&
        !hb_build_module(paths, HbModule::Cart, rom, rom_sha1, part(0.0f, split), error))
        return false;
    if (need_bios &&
        !hb_build_module(paths, HbModule::Bios, bios, bios_sha1, part(split, 1.0f), error))
        return false;
    return true;
}

// Says why a game can't start, in the log and, when there is a display, in a
// message box (the game has no window of its own yet at this point).
void report_blocker(const char* title, const std::string& message, bool show) {
    std::fprintf(stderr, "[hyperbolic] %s\n", message.c_str());
    std::fflush(stderr);
#if defined(GBAGAME_RECOMP_UI)
    if (show) SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_WARNING, title, message.c_str(), nullptr);
#else
    (void)title; (void)show;
#endif
}

constexpr const char* kNeedBios =
    "Hyperbolic needs your Game Boy Advance BIOS (gba_bios.bin, dumped from your own console) "
    "before it can start a game. Drop the file on the Hyperbolic window, or put it in the bios folder.";

// Called by the runtime once the ROM and BIOS are verified. All three games
// run on the player's own BIOS: it is recompiled once into a module they share
// (native/gba-bios), next to each game's own module. No BIOS, no start.
int prepare_native_code(const char* rom_path, const char* rom_sha1, const char* bios_path,
                        const char* bios_sha1, void* user) {
    const auto* ctx = static_cast<const NativeCodeContext*>(user);
    const HbGame& game = *ctx->game;
    const HbBuildPaths paths = hb_build_paths(ctx->exe_dir, game.id);
    const std::string rom = rom_path, sha = rom_sha1;
    const std::string bsha = bios_sha1 ? bios_sha1 : "";
    const char* helper_env = std::getenv("HYPERBOLIC_BOXART_HELPER");
    const bool helper = helper_env && *helper_env && *helper_env != '0';
    if (!(bios_path && bios_path[0] && bsha == kHbRetailBiosSha1)) {
        report_blocker("Hyperbolic", kNeedBios, !helper && ctx->windowed);
        return kExitBiosMissing;
    }
    const std::string bios = bios_path;
    if (!hb_module_current(paths, HbModule::Cart, sha) ||
        !hb_module_current(paths, HbModule::Bios, bsha)) {
        // The box-art helper (src/boxart.cpp) only ever uses a finished build.
        if (helper) return kExitBuildFailed;
        if (!hb_build_kit_present(paths)) {
            std::fprintf(stderr, "[hyperbolic] the game kit is missing from %s; reinstall "
                                 "Hyperbolic (exit %d)\n", paths.kit_dir.c_str(), kExitKitMissing);
            return kExitKitMissing;
        }
        auto job = [&](const HbProgress& progress, std::string* error) {
            return build_missing(paths, game, rom, sha, bios, bsha, progress, error);
        };
        std::string error;
        if (!hb_run_build_screen(job, game.title, game.theme, paths.out_dir + "/build.log", &error)) {
            if (error.empty()) return kExitBuildClosed;
            std::fprintf(stderr, "[hyperbolic] building %s failed: %s (exit %d)\n", game.title,
                         error.c_str(), kExitBuildFailed);
            return kExitBuildFailed;
        }
    }
    std::string error;
    if (!gbarecomp::load_game_module(hb_module_path(paths, HbModule::Cart),
                                     gbarecomp::GameModuleKind::Cart, rom_sha1, &error) ||
        !gbarecomp::load_game_module(hb_module_path(paths, HbModule::Bios),
                                     gbarecomp::GameModuleKind::Bios, bios_sha1, &error)) {
        std::fprintf(stderr, "[hyperbolic] %s (exit %d)\n", error.c_str(), kExitBuildFailed);
        return kExitBuildFailed;
    }
    return 0;
}

// --prepare --game <rom>: builds the game from the ROM without a window. Prints
// "progress <0..1> <text>" lines and exits 0, or with a code from launch_checks.h.
int run_prepare(std::string rom, const HbGame& game, const std::string& exe_dir) {
    std::string rom_sha1;
    if (const int code = hyperbolic_check_game(rom, exe_dir, game, &rom_sha1)) return code;
    const HbBuildPaths paths = hb_build_paths(exe_dir, game.id);
    if (!hb_build_kit_present(paths)) {
        std::fprintf(stderr, "[hyperbolic] the game kit is missing from %s (exit %d)\n",
                     paths.kit_dir.c_str(), kExitKitMissing);
        return kExitKitMissing;
    }
    const std::string bios = hyperbolic_retail_bios(exe_dir);
    if (bios.empty()) {
        std::fprintf(stderr, "[hyperbolic] %s (exit %d)\n", kNeedBios, kExitBiosMissing);
        return kExitBiosMissing;
    }
    const std::string bios_sha1 = kHbRetailBiosSha1;
    std::string error;
    auto line = [](float f, const std::string& text) {
        std::printf("progress %.3f %s\n", f, text.c_str());
        std::fflush(stdout);
    };
    if (!build_missing(paths, game, rom, rom_sha1, bios, bios_sha1, line, &error)) {
        std::fprintf(stderr, "[hyperbolic] building %s failed: %s (exit %d)\n", game.title,
                     error.c_str(), kExitBuildFailed);
        return kExitBuildFailed;
    }
    std::printf("progress 1 Ready\n");
    return 0;
}

// --kit-selftest: builds and loads a stand-in module with the game kit, no ROM
// needed (CI, and a first check for a player whose build fails).
extern "C" int runtime_has_static_entry(uint32_t pc, int thumb);
int run_kit_selftest(const std::string& exe_dir) {
    const HbBuildPaths paths = hb_build_paths(exe_dir, "selftest");
    if (!hb_build_kit_present(paths)) {
        std::fprintf(stderr, "kit-selftest: the game kit is missing from %s\n", paths.kit_dir.c_str());
        return kExitKitMissing;
    }
    std::string error;
    const std::string module = hb_kit_selftest(paths, &error);
    if (module.empty()) {
        std::fprintf(stderr, "kit-selftest: build failed: %s\n", error.c_str());
        return kExitBuildFailed;
    }
    if (!gbarecomp::load_game_module(module, gbarecomp::GameModuleKind::Cart, "selftest", &error) ||
        !runtime_has_static_entry(0x08000000u, 0)) {
        std::fprintf(stderr, "kit-selftest: load failed: %s\n", error.c_str());
        return kExitBuildFailed;
    }
    std::printf("kit-selftest: ok (%s)\n", module.c_str());
    return 0;
}

// ---- one game ---------------------------------------------------------------

// "Back to Hyperbolic" in the in-game menu (System): closes the game. Started
// from the picker, that is all it takes, because the picker is waiting for the
// game to end; started some other way (--play, --game, a shortcut), main()
// opens the picker afterwards.
bool g_back_to_launcher = false;

// ---- Display > Resolution ----------------------------------------------------
// The window's size in windowed mode, as a list of real resolutions next to
// the engine's own "Window scale" (whole multiples of 240x160). The game keeps
// its 3:2 shape inside the window (or widens, with a game's widescreen on).
// The choice is shared by the three games: hyperbolic.ini next to the program.
struct Resolution { int w, h; };
constexpr Resolution kResolutions[] = {
    {960, 640},   {1280, 720},  {1280, 800},  {1440, 960},  {1600, 900},
    {1920, 1080}, {1920, 1200}, {1920, 1280}, {2560, 1440}, {3440, 1440}, {3840, 2160},
};
std::string g_ini_path;                    // <exe dir>/hyperbolic.ini
std::vector<Resolution> g_resolutions;     // the ones that fit this display
std::vector<std::string> g_resolution_names;
std::vector<const char*> g_resolution_labels;
Resolution g_saved_resolution{0, 0};       // 0x0: follow the window scale
// Graphics > Upscaling: 0 off, or the HQx factor (2, 3, 4). Also in hyperbolic.ini.
int g_upscale = 0;
const char* const kUpscaleLabels[] = {"Off", "HQ2x", "HQ3x", "HQ4x"};

void load_resolution() {
    g_saved_resolution = {0, 0};
    g_upscale = 0;
    std::FILE* f = std::fopen(g_ini_path.c_str(), "r");
    if (!f) return;
    char line[128];
    while (std::fgets(line, sizeof(line), f)) {
        int w = 0, h = 0;
        int up = 0;
        if (std::sscanf(line, " resolution = %dx%d", &w, &h) == 2 && w >= 240 && h >= 160)
            g_saved_resolution = {w, h};
        else if (std::sscanf(line, " upscale = %d", &up) == 1 && (up == 0 || (up >= 2 && up <= 4)))
            g_upscale = up;
    }
    std::fclose(f);
}

void save_resolution() {
    std::FILE* f = std::fopen(g_ini_path.c_str(), "w");
    if (!f) return;
    std::fprintf(f, "# Hyperbolic's own settings, shared by the three games.\n");
    if (g_saved_resolution.w > 0)
        std::fprintf(f, "resolution = %dx%d\n", g_saved_resolution.w, g_saved_resolution.h);
    if (g_upscale) std::fprintf(f, "upscale = %d\n", g_upscale);
    std::fclose(f);
}

#if defined(GBAGAME_RECOMP_UI)
constexpr const char* kBackKey = "hyperbolic.back_to_launcher";
constexpr const char* kResolutionKey = "hyperbolic.resolution";
constexpr const char* kUpscaleKey = "hyperbolic.upscale";
RecompRuntimeUiItem g_menu_items[3];

void build_resolution_list() {
    int max_w = 1 << 30, max_h = 1 << 30;
#if defined(_WIN32)
    max_w = GetSystemMetrics(SM_CXSCREEN);
    max_h = GetSystemMetrics(SM_CYSCREEN);
#endif
    g_resolutions.clear();
    g_resolution_names.clear();
    g_resolution_labels.clear();
    g_resolution_names.push_back("From window scale");
    for (const Resolution& r : kResolutions) {
        if (r.w > max_w || r.h > max_h) continue;
        g_resolutions.push_back(r);
        g_resolution_names.push_back(std::to_string(r.w) + " x " + std::to_string(r.h));
    }
    for (const std::string& name : g_resolution_names) g_resolution_labels.push_back(name.c_str());
}

// The game's window: the menu is open in it, so it has the keyboard.
SDL_Window* game_window() {
    if (SDL_Window* w = SDL_GetKeyboardFocus()) return w;
    return SDL_GetMouseFocus();
}

int menu_get(const char* key, int* out) {
    if (std::strcmp(key, kUpscaleKey) == 0) {
        *out = g_upscale ? g_upscale - 1 : 0;   // Off, HQ2x, HQ3x, HQ4x
        return 1;
    }
    if (std::strcmp(key, kResolutionKey) != 0) return 0;
    *out = 0;
    // Show what the window really is: dragging its edge or changing the
    // window scale takes it off the list again.
    int w = g_saved_resolution.w, h = g_saved_resolution.h;
    if (SDL_Window* win = game_window()) {
        if (!(SDL_GetWindowFlags(win) & (SDL_WINDOW_FULLSCREEN | SDL_WINDOW_FULLSCREEN_DESKTOP)))
            SDL_GetWindowSize(win, &w, &h);
    }
    for (std::size_t i = 0; i < g_resolutions.size(); ++i)
        if (g_resolutions[i].w == w && g_resolutions[i].h == h) *out = static_cast<int>(i) + 1;
    return 1;
}

int menu_set(const char* key, int value) {
    if (std::strcmp(key, kUpscaleKey) == 0) {
        g_upscale = value >= 1 && value <= 3 ? value + 1 : 0;
#if defined(HYPERBOLIC_HQX)
        gbarecomp::set_player_hqx_scale(static_cast<unsigned>(g_upscale));
#endif
        save_resolution();
        return 1;
    }
    if (std::strcmp(key, kResolutionKey) != 0) return 0;
    if (value <= 0 || value > static_cast<int>(g_resolutions.size()))
        g_saved_resolution = {0, 0};   // windowed: the window scale, from the next start
    else
        g_saved_resolution = g_resolutions[static_cast<std::size_t>(value) - 1];
    // Windowed: the window's size now. Exclusive fullscreen: the monitor's
    // mode (0x0: the desktop's). Borderless: nothing, it covers the display.
    gbarecomp::host_set_window_size(g_saved_resolution.w, g_saved_resolution.h);
    save_resolution();
    return 1;
}

int menu_action(const char* key) {
    if (std::strcmp(key, kBackKey) != 0) return 0;
    g_back_to_launcher = true;
    SDL_Event quit{};
    quit.type = SDL_QUIT;   // the same path as closing the window: saves are flushed
    SDL_PushEvent(&quit);
    return 1;
}
#endif

// Runs `game`. `args` is the command line without Hyperbolic's own flags;
// `game_rom`, when set, is a ROM to start straight into (no launcher page).
int run_one_game(const HbGame& game, std::vector<std::string> args, std::string game_rom,
                 const std::string& exe_dir) {
    // Everything below is relative to Hyperbolic's folder: games/, saves/, mods/.
    std::error_code ec;
    fs::current_path(fs::u8path(exe_dir), ec);

    g_ini_path = path_string(fs::u8path(exe_dir) / "hyperbolic.ini");
    load_resolution();
    static std::string config, save, states, rom_cfg, boxart;
    boxart = hb_boxart_file(game);
    config = hb_game_config(game);
    save = hb_game_save(game);
    states = hb_game_states(game);
    rom_cfg = hb_game_rom_cfg(game);

    gbarecomp::RunOptions opts;
    opts.builtin_game_name = game.title;
    opts.builtin_rom_sha1 = game.sha1;
    opts.builtin_rom_crc32 = game.crc32;
    opts.mod_game_id = game.mod_game_id;
    opts.launcher_region = "USA";
    opts.launcher_game_version = GBARECOMP_GAME_VERSION;
    opts.launcher_game_config = config.c_str();
    opts.launcher_save_path = save.c_str();
    // Settings, controls and the BIOS choice are shared by the three games
    // (config.ini, keybinds.ini, bios.cfg); each game remembers its own ROM.
    opts.launcher_rom_cache_filename = rom_cfg.c_str();
    // Art made from the player's own ROM (src/boxart.h), when it exists.
    opts.launcher_boxart = boxart.c_str();
#if defined(GBAGAME_RECOMP_UI)
    g_menu_items[0] = RecompRuntimeUiItem{};
    g_menu_items[0].key = kBackKey;
    g_menu_items[0].section = "System";
    g_menu_items[0].label = "Back to Hyperbolic";
    g_menu_items[0].description = "Close this game and return to the game picker. Your in-game save is kept as usual.";
    g_menu_items[0].type = RECOMP_RUNTIME_UI_ACTION;
    build_resolution_list();
    g_menu_items[1] = RecompRuntimeUiItem{};
    g_menu_items[1].key = kResolutionKey;
    g_menu_items[1].section = "Display";
    g_menu_items[1].label = "Resolution";
    g_menu_items[1].description = "Windowed: the window's size. Exclusive fullscreen: the display's resolution (From window scale keeps your desktop's). Borderless always uses your desktop's. The game keeps its shape. Shared by the three games.";
    g_menu_items[1].type = RECOMP_RUNTIME_UI_CHOICE;
    g_menu_items[1].minimum = 0;
    g_menu_items[1].maximum = static_cast<int>(g_resolution_labels.size()) - 1;
    g_menu_items[1].step = 1;
    g_menu_items[1].choices = g_resolution_labels.data();
    g_menu_items[1].choice_count = g_resolution_labels.size();
#if defined(HYPERBOLIC_HQX)
    g_menu_items[2] = RecompRuntimeUiItem{};
    g_menu_items[2].key = kUpscaleKey;
    g_menu_items[2].section = "Graphics";
    g_menu_items[2].label = "Upscaling";
    g_menu_items[2].description = "Redraws the game's pixel art at 2, 3 or 4 times its size with HQx, smoothing edges and curves before it is scaled to the window. Off keeps the original pixels. Shared by the three games.";
    g_menu_items[2].type = RECOMP_RUNTIME_UI_CHOICE;
    g_menu_items[2].minimum = 0;
    g_menu_items[2].maximum = 3;
    g_menu_items[2].step = 1;
    g_menu_items[2].choices = kUpscaleLabels;
    g_menu_items[2].choice_count = 4;
    gbarecomp::set_player_hqx_scale(static_cast<unsigned>(g_upscale));
    const std::size_t extra_items = 3;
#else
    const std::size_t extra_items = 2;
#endif
    opts.ui_extra_items = g_menu_items;
    opts.ui_extra_item_count = extra_items;
    opts.ui_action = menu_action;
    opts.ui_get = menu_get;
    opts.ui_set = menu_set;
#endif
    // Open at the saved resolution (Display > Resolution), if there is one.
    opts.window_width = g_saved_resolution.w;
    opts.window_height = g_saved_resolution.h;

    // The game's own colours for its settings page and in-game menu (src/games.cpp).
    static std::string theme;
    theme = hb_theme_string(game.theme);
    opts.ui_theme = theme.c_str();

    opts.desktop_entry_id = "hyperbolic";
    opts.desktop_entry_name = "Hyperbolic";
    opts.desktop_entry_comment = "Three Game Boy Advance action RPGs, recompiled for PC";
    opts.desktop_entry_icon_ico = "assets/img/icon.ico";
    opts.desktop_entry_icon_png = "assets/img/icon.png";

    opts.launcher_expose_widescreen = false;
    opts.launcher_expose_adaptive_view = false;
    opts.freely_resizable_window = true;
    opts.ambient_bars_default = true;
    opts.expose_assist_tools = true;
    opts.rewind_history_seconds = 30;
    opts.rewind_capture_interval_frames = 15;
    opts.launcher_expose_sharp_filter = true;
    opts.launcher_default_sharp_filter = false;
    opts.launcher_expose_affine_filter = true;
    opts.launcher_default_affine_filter = false;
    if (game.configure) game.configure(opts);

    static NativeCodeContext native_ctx;
    native_ctx.exe_dir = exe_dir;
    native_ctx.game = &game;
    native_ctx.windowed = !has_arg(args, "--no-window") && !has_arg(args, "--frames") &&
                          !has_arg(args, "--capture-out");
    // The player's BIOS, the same one for all three games (bios/gba_bios.bin
    // or bios.cfg). A direct start without it stops here; with the settings
    // page the player can still pick it there.
    const std::string retail_bios = hyperbolic_retail_bios(exe_dir);
    if (!retail_bios.empty()) {
        if (!has_arg(args, "--bios")) args.insert(args.end(), {"--bios", retail_bios});
    } else if (!has_arg(args, "--bios") &&
               (!game_rom.empty() || has_arg(args, "--no-launcher"))) {
        report_blocker("Hyperbolic", kNeedBios, native_ctx.windowed);
        return kExitBiosMissing;
    }
    opts.prepare_native_code = prepare_native_code;
    opts.prepare_native_code_user = &native_ctx;

    if (!game_rom.empty()) {
        if (!has_arg(args, "--launcher") && !has_arg(args, "--no-launcher"))
            args.insert(args.begin() + 1, "--no-launcher");
        const char* mode = std::getenv("RECOMPLAUNCHER_MODE");
        if (mode && std::strcmp(mode, "bigpicture") == 0 && !has_arg(args, "--fullscreen") &&
            !has_arg(args, "--window"))
            args.insert(args.begin() + 1, "--fullscreen=1");
        if (const int code = hyperbolic_check_game(game_rom, exe_dir, game)) return code;
        hb_remember_rom(exe_dir, game.id, game_rom);
    }

    // The game's config, unless the command line names another.
    bool has_config = false;
    for (size_t i = 1; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a.size() > 5 && a.compare(a.size() - 5, 5, ".toml") == 0 && a[0] != '-') has_config = true;
    }
    if (!has_config) args.push_back(config);

#if defined(GBAGAME_RECOMP_UI)
    if (game_launcher_preboot(args, opts)) return 0;  // the player closed the launcher
#endif
    if (!game_rom.empty()) args.insert(args.end(), {"--rom", game_rom});
    // One save folder per game: saves/<id>/<id>.sav and saves/<id>/states.
    if (!has_arg(args, "--state-dir")) {
        fs::create_directories(fs::u8path(states), ec);
        args.insert(args.begin() + 1, {"--state-dir", states});
    }
    std::vector<char*> av;
    av.reserve(args.size());
    for (auto& arg : args) av.push_back(arg.data());
    return gbarecomp::run_game(static_cast<int>(av.size()), av.data(), opts);
}

}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string> args(argv, argv + argc);
    // Before anything starts SDL's controller support (the settings page can,
    // ahead of the game): SDL's device notifications and raw-input handling on
    // SDL's own thread, so a controller plug or unplug never blocks the game
    // thread. gbarecomp sets it too, and does the device re-scans on its
    // controller thread (host_window.cpp, start_pad_thread).
    {
        const char* pad_thread = std::getenv("GBARECOMP_PAD_THREAD");
        if (!(pad_thread && pad_thread[0] == '0')) SDL_SetHint(SDL_HINT_JOYSTICK_THREAD, "1");
    }
    if (has_arg(args, "--help") || has_arg(args, "-h")) {
        print_usage();
        return 0;
    }
    const std::string exe = self_path(argc > 0 ? argv[0] : nullptr);
    const std::string exe_dir = path_string(fs::u8path(exe).parent_path());

    if (take_flag(args, "--list-games")) {
        for (std::size_t i = 0; i < hb_game_count(); ++i) {
            const HbGame& g = hb_games()[i];
            std::printf("%-5s %s  %s  %s%s\n", g.id, g.game_code, g.sha1, g.title,
                        g.playable ? "" : "  (not ready yet)");
        }
        return 0;
    }
    if (take_flag(args, "--kit-selftest")) return run_kit_selftest(exe_dir);

    const bool prepare = take_flag(args, "--prepare");
    std::string play_id = take_value_arg(args, "--play");
    std::string game_rom = take_value_arg(args, "--game");
    if (!game_rom.empty()) {
        // The game runs from Hyperbolic's folder: keep the ROM path good there.
        std::error_code ec;
        const fs::path abs = fs::absolute(fs::u8path(game_rom), ec);
        if (!ec) game_rom = path_string(abs);
    }

    // --game <rom>: which game is it?
    const HbGame* game = nullptr;
    if (!play_id.empty()) {
        game = hb_find_game(play_id);
        if (!game) {
            std::fprintf(stderr, "[hyperbolic] no game called '%s' (log, log2, buu)\n", play_id.c_str());
            return 2;
        }
    } else if (!game_rom.empty()) {
        const std::string sha = hyperbolic_file_sha1(game_rom);
        game = hb_game_for_sha1(sha);
        if (!game) {
            std::fprintf(stderr, "[hyperbolic] %s isn't one of the supported ROMs; see "
                                 "--list-games (exit %d)\n", game_rom.c_str(),
                         sha.empty() ? kExitRomMissing : kExitWrongRom);
            return sha.empty() ? kExitRomMissing : kExitWrongRom;
        }
    }

    if (prepare) {
        if (!game || game_rom.empty()) {
            std::fprintf(stderr, "[hyperbolic] --prepare needs --game <rom> (exit %d)\n", kExitRomMissing);
            return kExitRomMissing;
        }
        return run_prepare(game_rom, *game, exe_dir);  // progress lines go to stdout: no log file
    }

    if (game) {
        if (!game->playable && !std::getenv("HYPERBOLIC_ALLOW_UNREADY")) {
            std::fprintf(stderr, "[hyperbolic] %s isn't ready in this version\n", game->title);
            return 2;
        }
        const char* helper = std::getenv("HYPERBOLIC_BOXART_HELPER");
        if (!(helper && *helper && *helper != '0')) hyperbolic_start_log(exe_dir);
        const int code = run_one_game(*game, args, game_rom, exe_dir);
        // "Back to Hyperbolic" from a game that the picker did not start.
        if (!g_back_to_launcher || std::getenv("HYPERBOLIC_FROM_PICKER")) return code;
    }

    // The picker. Each game runs as its own process; the picker returns after.
#if defined(_WIN32)
    _putenv_s("HYPERBOLIC_FROM_PICKER", "1");
#else
    setenv("HYPERBOLIC_FROM_PICKER", "1", 1);
#endif
    std::string last = game ? game->id : "";
    for (;;) {
        const HbPick pick = hb_run_picker(exe_dir, last);
        if (pick.id.empty()) return 0;
        last = pick.id;
        // Play goes straight into the game with the saved settings; the
        // settings page is the game's launcher page (ROM, display, sound,
        // controls, mods), which has its own Play button.
        std::vector<std::string> child = {"--play", pick.id};
        if (!pick.settings) child.push_back("--no-launcher");
        if (const char* extra = std::getenv("HYPERBOLIC_CHILD_ARGS")) {   // tests
            std::string word;
            for (const char* c = extra;; ++c) {
                if (*c == ' ' || *c == 0) {
                    if (!word.empty()) child.push_back(word);
                    word.clear();
                    if (*c == 0) break;
                } else {
                    word.push_back(*c);
                }
            }
        }
        const int code = run_self(exe, child);
        if (code < 0) {
            std::fprintf(stderr, "[hyperbolic] could not start %s\n", pick.id.c_str());
            return 1;
        }
        if (std::getenv("HYPERBOLIC_PICKER_FRAMES")) return code;   // tests: one round
    }
}
