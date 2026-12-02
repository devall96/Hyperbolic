#include "boxart.h"

#include "games.h"
#include "macos_bundle.h"

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <algorithm>
#include <vector>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {

// Nearest-neighbour upscale so the launcher's texture filtering keeps pixels crisp.
constexpr int kArtScale = 4;

// How to reach each game's title screen from power-on with the BIOS intro
// skipped: which button to tap once, when, and the frame to keep. Buu's Fury
// sits on its title by itself; the two Legacy of Goku games run an intro video
// until a button is pressed.
struct TitleRecipe {
    const char* id;
    int press_frame;        // 0: no press
    unsigned keys_down;     // KEYINPUT with the button held (active low)
    int title_frame;
};
constexpr TitleRecipe kRecipes[] = {
    {"log", 820, 0x03FE, 1000},    // A
    {"log2", 760, 0x03F7, 900},    // START
    {"buu", 0, 0x03FF, 900},
};

std::string trim(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t'))
        s.pop_back();
    std::size_t b = 0;
    while (b < s.size() && (s[b] == ' ' || s[b] == '\t')) ++b;
    s = s.substr(b);
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') s = s.substr(1, s.size() - 2);
    return s;
}

std::uint32_t rd32(const std::vector<std::uint8_t>& d, std::size_t o) {
    return d[o] | (d[o + 1] << 8) | (d[o + 2] << 16) | (std::uint32_t(d[o + 3]) << 24);
}

// Top-down RGB888 image decoded from the runtime's 24-bit --dump-bmp.
struct Rgb { int w = 0, h = 0; std::vector<std::uint8_t> px; };

bool read_bmp(const fs::path& bmp, Rgb& img) {
    std::ifstream in(bmp, std::ios::binary);
    std::vector<std::uint8_t> d((std::istreambuf_iterator<char>(in)), {});
    if (d.size() < 54 || d[0] != 'B' || d[1] != 'M') return false;
    const std::uint32_t off = rd32(d, 10);
    const std::int32_t w = std::int32_t(rd32(d, 18));
    std::int32_t h = std::int32_t(rd32(d, 22));
    const std::uint16_t bpp = std::uint16_t(d[28] | (d[29] << 8));
    if (bpp != 24 || w <= 0 || h == 0) return false;
    const bool bottom_up = h > 0;
    if (h < 0) h = -h;
    const std::size_t row = (std::size_t(w) * 3 + 3) & ~std::size_t(3);
    if (d.size() < off + row * std::size_t(h)) return false;
    img.w = w; img.h = h; img.px.resize(std::size_t(w) * h * 3);
    for (int y = 0; y < h; ++y) {
        const std::size_t src = off + row * std::size_t(bottom_up ? (h - 1 - y) : y);
        for (int x = 0; x < w; ++x) {   // BGR -> RGB
            img.px[(std::size_t(y) * w + x) * 3 + 0] = d[src + std::size_t(x) * 3 + 2];
            img.px[(std::size_t(y) * w + x) * 3 + 1] = d[src + std::size_t(x) * 3 + 1];
            img.px[(std::size_t(y) * w + x) * 3 + 2] = d[src + std::size_t(x) * 3 + 0];
        }
    }
    return true;
}

// RGB888 title frame -> 24-bit TGA, upscaled.
bool rgb_to_tga(const Rgb& img, const fs::path& tga, int scale) {
    const int w = img.w, h = img.h;

    const int W = w * scale, H = h * scale;
    std::vector<std::uint8_t> out;
    out.reserve(18 + std::size_t(W) * H * 3);
    const std::uint8_t hdr[18] = {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                  std::uint8_t(W), std::uint8_t(W >> 8),
                                  std::uint8_t(H), std::uint8_t(H >> 8), 24, 0x20};  // top-left origin
    out.insert(out.end(), hdr, hdr + 18);
    for (int y = 0; y < H; ++y) {
        const std::size_t src_row = std::size_t(y / scale) * w * 3;
        for (int x = 0; x < W; ++x) {
            const std::size_t s = src_row + std::size_t(x / scale) * 3;
            out.push_back(img.px[s + 2]);   // TGA stores BGR
            out.push_back(img.px[s + 1]);
            out.push_back(img.px[s]);
        }
    }
    fs::create_directories(tga.parent_path());
    std::ofstream o(tga, std::ios::binary);
    o.write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
    return bool(o);
}

// Hyperbolic started as a hidden helper: it renders the title screen to a BMP.
// The env vars keep it from writing diagnostics or recursing into this function.
#if defined(_WIN32)
fs::path exe_path() {
    std::wstring buf(32768, L'\0');
    const DWORD n = GetModuleFileNameW(nullptr, buf.data(), DWORD(buf.size()));
    buf.resize(n);
    return fs::path(buf);
}

std::wstring quote(const fs::path& p) { return L"\"" + p.wstring() + L"\""; }

bool run_hidden(const fs::path& exe, const std::vector<fs::path>& args, const fs::path& cwd,
                const fs::path& trace, unsigned timeout_ms) {
    std::wstring cmd = quote(exe);
    for (const auto& a : args) cmd += L" " + quote(a);
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    SetEnvironmentVariableW(L"GBARECOMP_DIAGNOSTICS", L"0");
    SetEnvironmentVariableW(L"HYPERBOLIC_NO_BOXART", L"1");
    SetEnvironmentVariableW(L"HYPERBOLIC_BOXART_HELPER", L"1");  // never builds the game
    SetEnvironmentVariableW(L"GBARECOMP_INPUT_REPLAY", trace.empty() ? nullptr : trace.wstring().c_str());
    const BOOL ok = CreateProcessW(nullptr, cmd.data(), nullptr, nullptr, FALSE,
                                   CREATE_NO_WINDOW, nullptr, cwd.wstring().c_str(), &si, &pi);
    SetEnvironmentVariableW(L"GBARECOMP_DIAGNOSTICS", nullptr);
    SetEnvironmentVariableW(L"HYPERBOLIC_NO_BOXART", nullptr);
    SetEnvironmentVariableW(L"HYPERBOLIC_BOXART_HELPER", nullptr);
    SetEnvironmentVariableW(L"GBARECOMP_INPUT_REPLAY", nullptr);
    if (!ok) return false;
    const bool done = WaitForSingleObject(pi.hProcess, timeout_ms) == WAIT_OBJECT_0;
    DWORD code = 1;
    if (done) GetExitCodeProcess(pi.hProcess, &code);
    else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return done && code == 0;
}
#else
fs::path exe_path() {
#if defined(__APPLE__)
    return fs::path(hyperbolic_macos_executable_path());
#else
    std::error_code ec;
    return fs::read_symlink("/proc/self/exe", ec);
#endif
}

bool run_hidden(const fs::path& exe, const std::vector<fs::path>& args, const fs::path& cwd,
                const fs::path& trace, unsigned timeout_ms) {
    std::vector<std::string> owned{exe.string()};
    for (const auto& a : args) owned.push_back(a.string());
    std::vector<char*> argv;
    for (auto& a : owned) argv.push_back(a.data());
    argv.push_back(nullptr);

    const pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        setenv("GBARECOMP_DIAGNOSTICS", "0", 1);
        setenv("HYPERBOLIC_NO_BOXART", "1", 1);
        setenv("HYPERBOLIC_BOXART_HELPER", "1", 1);  // never builds the game
        if (!trace.empty()) setenv("GBARECOMP_INPUT_REPLAY", trace.c_str(), 1);
        setenv("SDL_VIDEODRIVER", "dummy", 1);   // --no-window; never open a display
        setenv("SDL_AUDIODRIVER", "dummy", 1);
        if (const int null = open("/dev/null", O_RDWR); null >= 0) {
            dup2(null, 0); dup2(null, 1); dup2(null, 2);
            if (null > 2) close(null);
        }
        if (chdir(cwd.c_str()) != 0) _exit(127);
        execv(owned[0].c_str(), argv.data());
        _exit(127);
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    int status = 0;
    for (;;) {
        const pid_t r = waitpid(pid, &status, WNOHANG);
        if (r == pid) return WIFEXITED(status) && WEXITSTATUS(status) == 0;
        if (r < 0) return false;
        if (std::chrono::steady_clock::now() >= deadline) {
            kill(pid, SIGKILL);
            waitpid(pid, &status, 0);
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
}
#endif

}  // namespace

std::string hb_boxart_file(const HbGame& game) {
    return std::string("assets/img/boxart_") + game.id + ".tga";
}

bool hb_boxart_present(const std::string& exe_dir, const HbGame& game) {
    std::error_code ec;
    return fs::exists(fs::u8path(exe_dir) / hb_boxart_file(game), ec);
}

bool hb_make_boxart(const std::string& exe_dir, const HbGame& game, const std::string& rom) {
    if (const char* e = std::getenv("HYPERBOLIC_NO_BOXART"); e && *e && *e != '0') return false;
    const TitleRecipe* recipe = nullptr;
    for (const TitleRecipe& r : kRecipes)
        if (std::string(r.id) == game.id) recipe = &r;
    std::error_code ec;
    const fs::path exe = exe_path();
    if (!recipe || exe.empty() || rom.empty() || !fs::exists(fs::u8path(rom), ec)) return false;
    const fs::path dir = fs::u8path(exe_dir);
    const fs::path art = dir / hb_boxart_file(game);

    const fs::path tmp = fs::temp_directory_path(ec) / (std::string("hyperbolic-boxart-") + game.id);
    fs::create_directories(tmp, ec);
    const fs::path bmp = tmp / "title.bmp";
    const fs::path scratch_save = tmp / "scratch.sav";  // never the player's save
    const fs::path trace = tmp / "keys.txt";
    fs::remove(bmp, ec);
    fs::remove(scratch_save, ec);
    {
        std::ofstream t(trace);
        t << "# gbarecomp-keyinput-v1\n0,0x03FF\n";
        if (recipe->press_frame > 0) {
            char line[64];
            std::snprintf(line, sizeof(line), "%d,0x%04X\n%d,0x03FF\n", recipe->press_frame,
                          recipe->keys_down, recipe->press_frame + 6);
            t << line;
        }
    }
    const std::vector<fs::path> args = {"--play", game.id, "--no-launcher", "--no-window",
                                        "--bios-skip-intro", "--volume", "0", "--frames",
                                        std::to_string(recipe->title_frame), "--dump-bmp", bmp,
                                        "--rom", fs::u8path(rom), "--save-path", scratch_save};
    Rgb title;
    bool made = false;
    if (run_hidden(exe, args, dir, trace, 30000) && read_bmp(bmp, title)) {
        made = rgb_to_tga(title, art, kArtScale);
        if (made)
            std::fprintf(stderr, "[hyperbolic] box art for %s made from your ROM's title screen: %s\n",
                         game.short_title, art.string().c_str());
    }
    fs::remove(bmp, ec);
    fs::remove(scratch_save, ec);
    fs::remove(trace, ec);
    return made;
}
