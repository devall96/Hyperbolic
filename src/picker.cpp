// Hyperbolic: the game picker (see picker.h). All of it is drawn here from
// shapes and text: no game art, no logos.
#include "picker.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <vector>

#include <atomic>
#include <thread>

#include "boxart.h"
#include "game_build.h"
#include "games.h"
#include "launch_checks.h"

#if defined(GBAGAME_RECOMP_UI)
#include "desktop_scale.h"

#include <SDL.h>
#include <SDL_opengl.h>
#include "imgui.h"
#include "backends/imgui_impl_opengl3.h"
#include "backends/imgui_impl_sdl2.h"
#endif

namespace fs = std::filesystem;

namespace {

std::string u8(const fs::path& p) {
    const auto s = p.u8string();
    return std::string(s.begin(), s.end());
}

enum class CardState { ComingSoon, NeedsRom, RomMissing, NeedsBios, ReadyToBuild, Ready };

struct Card {
    const HbGame* game = nullptr;
    CardState state = CardState::NeedsRom;
    std::string rom;
};

// Where a card stands: is there a ROM for it, and is its module built?
void refresh(Card& card, const std::string& exe_dir) {
    const HbGame& g = *card.game;
    card.rom = hb_remembered_rom(exe_dir, g.id);
    std::error_code ec;
    if (!g.playable) { card.state = CardState::ComingSoon; return; }
    if (card.rom.empty()) { card.state = CardState::NeedsRom; return; }
    if (!fs::exists(fs::u8path(card.rom), ec)) { card.state = CardState::RomMissing; return; }
    // Every game runs on the player's Game Boy Advance BIOS.
    if (hyperbolic_retail_bios(exe_dir).empty()) { card.state = CardState::NeedsBios; return; }
    const HbBuildPaths paths = hb_build_paths(exe_dir, g.id);
    card.state = hb_module_current(paths, HbModule::Cart, g.sha1) &&
                         hb_module_current(paths, HbModule::Bios, kHbRetailBiosSha1)
                     ? CardState::Ready : CardState::ReadyToBuild;
}

// Identifies a file by SHA-1 and remembers it for its game. Returns the game,
// or null when it isn't one of the supported ROMs.
const HbGame* adopt_rom(const std::string& exe_dir, const std::string& path) {
    std::error_code ec;
    const auto size = fs::file_size(fs::u8path(path), ec);
    if (ec || size < 0x100000 || size > 0x2000000) return nullptr;   // 1..32 MB
    const HbGame* game = hb_game_for_sha1(hyperbolic_file_sha1(path));
    if (game) hb_remember_rom(exe_dir, game->id, path);
    return game;
}

// .gba files the player put in <exe_dir>/roms, for games with no ROM yet.
void scan_roms_folder(const std::string& exe_dir, const std::vector<Card>& cards) {
    bool any_missing = false;
    for (const Card& c : cards)
        if (c.state == CardState::NeedsRom || c.state == CardState::RomMissing ||
            (c.state == CardState::ComingSoon && c.rom.empty()))
            any_missing = true;
    if (!any_missing) return;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(fs::u8path(exe_dir) / "roms", ec)) {
        std::string ext = entry.path().extension().string();
        for (auto& ch : ext) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        if (ext != ".gba") continue;
        const std::string path = u8(entry.path());
        bool known = false;
        for (const Card& c : cards)
            if (c.rom == path) known = true;
        if (!known) adopt_rom(exe_dir, path);
    }
}

}  // namespace

std::string hb_remembered_rom(const std::string& exe_dir, const std::string& game_id) {
    const HbGame* game = hb_find_game(game_id);
    if (!game) return {};
    std::ifstream in(fs::u8path(exe_dir) / hb_game_rom_cfg(*game));
    std::string line;
    std::getline(in, line);
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line.empty()) return {};
    fs::path p = fs::u8path(line);
    if (p.is_relative()) p = fs::u8path(exe_dir) / p;
    return u8(p);
}

void hb_remember_rom(const std::string& exe_dir, const std::string& game_id,
                     const std::string& rom_path) {
    const HbGame* game = hb_find_game(game_id);
    if (!game) return;
    std::error_code ec;
    const fs::path abs = fs::absolute(fs::u8path(rom_path), ec);
    std::ofstream out(fs::u8path(exe_dir) / hb_game_rom_cfg(*game), std::ios::trunc);
    out << u8(ec ? fs::u8path(rom_path) : abs) << "\n";
}

#if !defined(GBAGAME_RECOMP_UI)

HbPick hb_run_picker(const std::string&, const std::string&) {
    std::fprintf(stderr, "[hyperbolic] this build has no picker; start a game with --play <id>\n");
    return {};
}

#else

namespace {

// A game's art as a GL texture (the 24-bit TGA src/boxart.cpp writes).
struct ArtTexture {
    GLuint id = 0;
    int w = 0, h = 0;
};

bool load_tga(const fs::path& path, ArtTexture& out) {
    std::ifstream in(path, std::ios::binary);
    std::vector<unsigned char> d((std::istreambuf_iterator<char>(in)), {});
    if (d.size() < 18 || d[2] != 2 || (d[16] != 24 && d[16] != 32)) return false;
    const int bpp = d[16] / 8;
    const int w = d[12] | (d[13] << 8), h = d[14] | (d[15] << 8);
    const std::size_t off = 18u + d[0];
    if (w <= 0 || h <= 0 || d.size() < off + static_cast<std::size_t>(w) * h * bpp) return false;
    const bool top_down = (d[17] & 0x20) != 0;
    std::vector<unsigned char> rgba(static_cast<std::size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y) {
        const unsigned char* src = d.data() + off + static_cast<std::size_t>(top_down ? y : h - 1 - y) * w * bpp;
        unsigned char* dst = rgba.data() + static_cast<std::size_t>(y) * w * 4;
        for (int x = 0; x < w; ++x) {
            dst[x * 4 + 0] = src[x * bpp + 2];
            dst[x * 4 + 1] = src[x * bpp + 1];
            dst[x * 4 + 2] = src[x * bpp + 0];
            dst[x * 4 + 3] = bpp == 4 ? src[x * bpp + 3] : 255;
        }
    }
    if (!out.id) glGenTextures(1, &out.id);
    glBindTexture(GL_TEXTURE_2D, out.id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812F /* GL_CLAMP_TO_EDGE */);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812F);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    out.w = w;
    out.h = h;
    return true;
}

ImU32 rgba(unsigned hex, float alpha = 1.0f) {
    return IM_COL32((hex >> 16) & 0xFF, (hex >> 8) & 0xFF, hex & 0xFF,
                    static_cast<int>(alpha * 255.0f));
}
ImVec4 rgbaf(unsigned hex, float alpha = 1.0f) {
    return ImVec4(((hex >> 16) & 0xFF) / 255.f, ((hex >> 8) & 0xFF) / 255.f,
                  (hex & 0xFF) / 255.f, alpha);
}

// Hyperbolic's colours (also src/main.cpp ui_theme).
constexpr unsigned kBg = 0x0B0B1A, kPanel = 0x15152B, kPanelHi = 0x1E1E3C, kText = 0xF2EEE6,
                   kMuted = 0x9A96B0, kAccent = 0xFF8A1F, kGold = 0xFFD23F, kGood = 0x7BE0B0,
                   kWarn = 0xF0A070;


// The mark on each card: the two branches of a hyperbola and its asymptotes.
void draw_hyperbola(ImDrawList* dl, ImVec2 centre, float size, ImU32 colour, ImU32 faint,
                    float thickness) {
    dl->AddLine(ImVec2(centre.x - size, centre.y - size), ImVec2(centre.x + size, centre.y + size),
                faint, std::max(1.0f, thickness * 0.25f));
    dl->AddLine(ImVec2(centre.x - size, centre.y + size), ImVec2(centre.x + size, centre.y - size),
                faint, std::max(1.0f, thickness * 0.25f));
    const float a = size * 0.32f;
    for (int side = -1; side <= 1; side += 2) {
        dl->PathClear();
        for (int i = -24; i <= 24; ++i) {
            const float t = static_cast<float>(i) / 24.0f * 1.75f;
            const float x = a * std::cosh(t), y = a * std::sinh(t);
            if (x > size) continue;
            dl->PathLineTo(ImVec2(centre.x + side * x, centre.y + y));
        }
        dl->PathStroke(colour, 0, thickness);
    }
}

// The window's picture as a 24-bit .bmp (test hook; see the end of the loop).
void save_bmp(const char* path, int w, int h) {
    if (w <= 0 || h <= 0) return;
    const int row = (w * 3 + 3) & ~3;
    std::vector<unsigned char> pixels(static_cast<std::size_t>(row) * h);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadBuffer(GL_FRONT);
    glReadPixels(0, 0, w, h, 0x80E0 /* GL_BGR */, GL_UNSIGNED_BYTE, pixels.data());
    unsigned char head[54] = {0x42, 0x4D};
    auto put = [&](int at, unsigned v) {
        for (int i = 0; i < 4; ++i) head[at + i] = static_cast<unsigned char>(v >> (8 * i));
    };
    put(2, 54u + static_cast<unsigned>(pixels.size()));
    put(10, 54);
    put(14, 40);
    put(18, static_cast<unsigned>(w));
    put(22, static_cast<unsigned>(h));
    head[26] = 1;
    head[28] = 24;
    put(34, static_cast<unsigned>(pixels.size()));
    if (std::FILE* f = std::fopen(path, "wb")) {
        std::fwrite(head, 1, sizeof(head), f);
        std::fwrite(pixels.data(), 1, pixels.size(), f);
        std::fclose(f);
    }
}

const char* state_text(CardState s) {
    switch (s) {
        case CardState::ComingSoon:   return "Not ready yet";
        case CardState::NeedsRom:     return "Needs your ROM";
        case CardState::RomMissing:   return "Your ROM has moved";
        case CardState::NeedsBios:    return "Needs your BIOS";
        case CardState::ReadyToBuild: return "Ready to build";
        case CardState::Ready:        return "Ready";
    }
    return "";
}

const char* state_hint(CardState s) {
    switch (s) {
        case CardState::ComingSoon:
            return "This game is still being brought up in Hyperbolic.";
        case CardState::NeedsRom:
        case CardState::RomMissing:
            return "Drop your own .gba file on this window, or press Enter to browse for it.";
        case CardState::NeedsBios:
            return "Drop your Game Boy Advance BIOS (gba_bios.bin) on this window, or put it in the bios folder.";
        case CardState::ReadyToBuild:
            return "The first start builds the game from your ROM. It takes a minute or two, once.";
        case CardState::Ready:
            return "Press Enter to play.";
    }
    return "";
}

}  // namespace

HbPick hb_run_picker(const std::string& exe_dir, const std::string& last_id) {
    std::vector<Card> cards;
    int selected = 0;
    for (std::size_t i = 0; i < hb_game_count(); ++i) {
        Card c;
        c.game = &hb_games()[i];
        refresh(c, exe_dir);
        cards.push_back(c);
    }
    scan_roms_folder(exe_dir, cards);
    for (std::size_t i = 0; i < cards.size(); ++i) {
        refresh(cards[i], exe_dir);
        if (last_id.empty() ? cards[i].game->playable : last_id == cards[i].game->id)
            selected = static_cast<int>(i);
    }

    if (SDL_InitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "[hyperbolic] no display: %s\n", SDL_GetError());
        return {};
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#if defined(__APPLE__)
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
    // The layout is made for kBaseW x kBaseH and grows with the window, so the text
    // stays readable on a large or high-resolution screen.
    constexpr int kBaseW = 1120, kBaseH = 630, kMinW = 860, kMinH = 520;
    const float desktop = gbarecomp::x11_window_scale(kBaseW, kBaseH);
    SDL_Window* window = SDL_CreateWindow("Hyperbolic", SDL_WINDOWPOS_CENTERED,
                                          SDL_WINDOWPOS_CENTERED,
                                          static_cast<int>(kBaseW * desktop),
                                          static_cast<int>(kBaseH * desktop),
                                          SDL_WINDOW_OPENGL | SDL_WINDOW_ALLOW_HIGHDPI |
                                              SDL_WINDOW_RESIZABLE);
    // To the front with keyboard focus, as recomp-ui's launcher does: started
    // from a shortcut or another program Windows can open it behind, and SDL
    // ignores controllers until the window has focus.
    if (window && !std::getenv("HYPERBOLIC_PICKER_FRAMES")) {
        SDL_SetHint(SDL_HINT_FORCE_RAISEWINDOW, "1");
        SDL_RaiseWindow(window);
        SDL_SetHint(SDL_HINT_FORCE_RAISEWINDOW, "0");
    }
    SDL_GLContext gl = window ? SDL_GL_CreateContext(window) : nullptr;
    if (!window || !gl) {
        std::fprintf(stderr, "[hyperbolic] could not open the picker window: %s\n", SDL_GetError());
        if (window) SDL_DestroyWindow(window);
        SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER);
        return {};
    }
    SDL_SetWindowMinimumSize(window, static_cast<int>(kMinW * desktop),
                             static_cast<int>(kMinH * desktop));
    SDL_GL_MakeCurrent(window, gl);
    SDL_GL_SetSwapInterval(1);
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    std::vector<SDL_GameController*> pads;
    for (int i = 0; i < SDL_NumJoysticks(); ++i)
        if (SDL_IsGameController(i))
            if (SDL_GameController* pad = SDL_GameControllerOpen(i)) pads.push_back(pad);

    IMGUI_CHECKVERSION();
    ImGuiContext* previous = ImGui::GetCurrentContext();
    ImGuiContext* ctx = ImGui::CreateContext();
    ImGui::SetCurrentContext(ctx);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    ImFont* body = nullptr;
    ImFont* small = nullptr;
    ImFont* title = nullptr;
    ImFont* big = nullptr;
    std::string fonts = "assets/fonts/";
    if (char* base = SDL_GetBasePath()) {
        fonts = std::string(base) + "assets/fonts/";
        SDL_free(base);
    }
    // Kanit for text, Bangers (ui_title) for the name and the card titles.
    auto load_fonts = [&](float zoom) {
        const std::string body_ttf = fonts + "ui_body.ttf", bold_ttf = fonts + "ui_title.ttf";
        std::error_code ec;
        io.Fonts->Clear();
        body = small = title = big = nullptr;
        const ImWchar* ranges = io.Fonts->GetGlyphRangesDefault();
        if (fs::exists(fs::u8path(body_ttf), ec)) {
            body = io.Fonts->AddFontFromFileTTF(body_ttf.c_str(), 20.0f * zoom, nullptr, ranges);
            small = io.Fonts->AddFontFromFileTTF(body_ttf.c_str(), 16.0f * zoom, nullptr, ranges);
        }
        if (fs::exists(fs::u8path(bold_ttf), ec)) {
            title = io.Fonts->AddFontFromFileTTF(bold_ttf.c_str(), 26.0f * zoom, nullptr, ranges);
            big = io.Fonts->AddFontFromFileTTF(bold_ttf.c_str(), 44.0f * zoom, nullptr, ranges);
        }
    };
    // Layout units to window units, in steps so that dragging the window's edge
    // doesn't make new fonts for every pixel. A window under the base size keeps
    // the text as it is and narrows the cards.
    auto wanted_zoom = [&]() {
        int w = 0, h = 0;
        SDL_GetWindowSize(window, &w, &h);
        const float fit = std::min(w / static_cast<float>(kBaseW), h / static_cast<float>(kBaseH));
        const float zoom = std::max(fit, std::min({desktop, w / static_cast<float>(kMinW),
                                                   h / static_cast<float>(kMinH)}));
        return std::clamp(std::floor(zoom * 20.0f + 0.01f) / 20.0f, 1.0f, 6.0f);
    };
    float zoom = wanted_zoom();
    load_fonts(zoom);
    ImGui_ImplSDL2_InitForOpenGL(window, gl);
    ImGui_ImplOpenGL3_Init("#version 150");

    HbPick result;
    std::string notice;
    Uint32 notice_until = 0;
    bool done = false;

    // Box art from the player's own ROMs: load what is there, and make what is
    // missing in the background for the games that are already built (about a
    // second each, no window). A card shows its mark until its art is ready.
    std::vector<ArtTexture> art(cards.size());
    std::vector<std::atomic<int>> art_made(cards.size());
    // The app icon for the header (art/icon/make_icon.py, staged as brand_game.tga).
    ArtTexture icon_tex;
    load_tga(fs::u8path(exe_dir) / "assets" / "img" / "brand_game.tga", icon_tex);
    for (std::size_t i = 0; i < cards.size(); ++i) {
        art_made[i] = 0;
        // HYPERBOLIC_NO_BOXART=1 shows the cards with Hyperbolic's own marks only
        // (for pictures of the picker that hold nothing from a game).
        const char* no_art = std::getenv("HYPERBOLIC_NO_BOXART");
        if (!(no_art && *no_art && *no_art != '0') && hb_boxart_present(exe_dir, *cards[i].game))
            load_tga(fs::u8path(exe_dir) / hb_boxart_file(*cards[i].game), art[i]);
    }
    std::atomic<bool> art_stop{false};
    std::thread art_worker([&]() {
        for (std::size_t i = 0; i < cards.size() && !art_stop; ++i) {
            if (cards[i].state != CardState::Ready || hb_boxart_present(exe_dir, *cards[i].game))
                continue;
            if (hb_make_boxart(exe_dir, *cards[i].game, cards[i].rom)) art_made[i] = 1;
        }
    });
    auto pick = [&](int index, bool settings) {
        const Card& c = cards[static_cast<std::size_t>(index)];
        if (c.state == CardState::ComingSoon) {
            notice = std::string(c.game->short_title) + " isn't ready in Hyperbolic yet.";
            notice_until = SDL_GetTicks() + 4000;
            return;
        }
        if (c.state == CardState::NeedsBios && !settings) {
            notice = "Hyperbolic needs your Game Boy Advance BIOS first: drop gba_bios.bin on this window.";
            notice_until = SDL_GetTicks() + 8000;
            return;
        }
        result.id = c.game->id;
        // Without a ROM, the game's page is where the player browses for one.
        result.settings = settings || c.state == CardState::NeedsRom ||
                          c.state == CardState::RomMissing;
        done = true;
    };
    auto play = [&](int index) { pick(index, false); };

    while (!done) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            ImGui_ImplSDL2_ProcessEvent(&e);
            const int n = static_cast<int>(cards.size());
            if (e.type == SDL_QUIT ||
                (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE)) {
                done = true;
            } else if (e.type == SDL_KEYDOWN) {
                switch (e.key.keysym.sym) {
                    case SDLK_LEFT:  case SDLK_a: selected = (selected + n - 1) % n; break;
                    case SDLK_RIGHT: case SDLK_d: selected = (selected + 1) % n; break;
                    case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE: play(selected); break;
                    case SDLK_TAB: case SDLK_s: pick(selected, true); break;
                    case SDLK_ESCAPE: done = true; break;
                    default: break;
                }
            } else if (e.type == SDL_CONTROLLERBUTTONDOWN) {
                switch (e.cbutton.button) {
                    case SDL_CONTROLLER_BUTTON_DPAD_LEFT:  selected = (selected + n - 1) % n; break;
                    case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: selected = (selected + 1) % n; break;
                    case SDL_CONTROLLER_BUTTON_A: case SDL_CONTROLLER_BUTTON_START:
                        play(selected); break;
                    case SDL_CONTROLLER_BUTTON_Y: case SDL_CONTROLLER_BUTTON_X:
                        pick(selected, true); break;
                    case SDL_CONTROLLER_BUTTON_B: done = true; break;
                    default: break;
                }
            } else if (e.type == SDL_CONTROLLERDEVICEADDED) {
                if (SDL_GameController* pad = SDL_GameControllerOpen(e.cdevice.which))
                    pads.push_back(pad);
            } else if (e.type == SDL_DROPFILE && e.drop.file) {
                const std::string path = e.drop.file;
                SDL_free(e.drop.file);
                std::error_code size_ec;
                const auto dropped_size = fs::file_size(fs::u8path(path), size_ec);
                if (!size_ec && dropped_size == 16384u) {
                    // A 16 KB file is a BIOS, not a ROM.
                    if (hyperbolic_is_retail_bios(path)) {
                        hyperbolic_remember_bios(exe_dir, path);
                        notice = "Found your Game Boy Advance BIOS.";
                        for (Card& c : cards) refresh(c, exe_dir);
                    } else {
                        notice = "That 16 KB file isn't the standard Game Boy Advance BIOS dump.";
                    }
                } else if (const HbGame* game = adopt_rom(exe_dir, path)) {
                    notice = std::string("Found ") + game->title + ".";
                    for (std::size_t i = 0; i < cards.size(); ++i) {
                        refresh(cards[i], exe_dir);
                        if (cards[i].game == game) selected = static_cast<int>(i);
                    }
                } else {
                    notice = "That file isn't one of the three supported ROMs (USA releases) or the BIOS.";
                }
                notice_until = SDL_GetTicks() + 6000;
            }
        }

        for (std::size_t i = 0; i < cards.size(); ++i)
            if (art_made[i].exchange(0))
                load_tga(fs::u8path(exe_dir) / hb_boxart_file(*cards[i].game), art[i]);

        if (const float now = wanted_zoom(); now != zoom) {
            zoom = now;
            ImGui_ImplOpenGL3_DestroyFontsTexture();
            load_fonts(zoom);
            ImGui_ImplOpenGL3_CreateFontsTexture();
        }
        const auto px = [zoom](float v) { return v * zoom; };
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        const ImVec2 screen = io.DisplaySize;
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(screen);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, rgbaf(kBg));
        ImGui::Begin("picker", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
        ImDrawList* dl = ImGui::GetWindowDrawList();

        // Header: the mark and the name.
        const float margin = px(40);
        if (icon_tex.id) {
            dl->AddImageRounded((ImTextureID)(intptr_t)icon_tex.id, ImVec2(margin, px(32)),
                                ImVec2(margin + px(52), px(84)), ImVec2(0, 0), ImVec2(1, 1),
                                IM_COL32_WHITE, px(11));
        } else {
            draw_hyperbola(dl, ImVec2(margin + px(26), px(58)), px(26), rgba(kAccent),
                           rgba(kMuted, 0.35f), px(3));
        }
        if (big) ImGui::PushFont(big);
        dl->AddText(ImVec2(margin + px(66), px(32)), rgba(kText), "Hyperbolic");
        if (big) ImGui::PopFont();
        if (small) ImGui::PushFont(small);
        const char* tagline = "Three Game Boy Advance action RPGs, recompiled for PC from your own ROMs";
        dl->AddText(ImVec2(margin + px(68), px(84)), rgba(kMuted), tagline);
        if (small) ImGui::PopFont();

        // Cards.
        const int n = static_cast<int>(cards.size());
        const float gap = px(24), top = px(132), bottom = px(96);
        const float card_w = (screen.x - margin * 2 - gap * (n - 1)) / n;
        const float card_h = screen.y - top - bottom;
        for (int i = 0; i < n; ++i) {
            const Card& c = cards[static_cast<std::size_t>(i)];
            const ImVec2 p0(margin + i * (card_w + gap), top);
            const ImVec2 p1(p0.x + card_w, p0.y + card_h);
            ImGui::SetCursorScreenPos(p0);
            ImGui::PushID(i);
            // The card plays the game; its foot holds the Play and Settings
            // buttons, drawn below, so the card's own click area stops above them.
            const float foot_h = px(40 + 28);
            if (ImGui::InvisibleButton("card", ImVec2(card_w, card_h - foot_h))) {
                selected = i;
                play(i);
            }
            if (ImGui::IsItemHovered() && (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f))
                selected = i;
            ImGui::PopID();
            const bool on = i == selected;
            const bool dim = c.state == CardState::ComingSoon;
            // Each card wears its game's colours (src/games.cpp).
            const HbTheme& th = c.game->theme;
            const unsigned accent = th.accent;
            dl->AddRectFilled(p0, p1, rgba(on ? th.panel_hovered : th.panel, dim ? 0.5f : 1.0f), px(14));
            dl->AddRect(p0, p1, rgba(th.border, on ? 0.0f : 0.45f), px(14), 0, px(1.5f));
            // The art panel: a soft wash of the card's colour with the mark.
            const ImVec2 a0(p0.x + px(14), p0.y + px(14)), a1(p1.x - px(14), p0.y + card_h * 0.48f);
            dl->AddRectFilledMultiColor(a0, a1, rgba(th.background2), rgba(th.background2),
                                        rgba(th.background), rgba(th.background));
            dl->AddRectFilledMultiColor(a0, a1, rgba(th.accent2, dim ? 0.06f : 0.22f),
                                        rgba(accent, dim ? 0.04f : 0.14f), rgba(th.background, 0.0f),
                                        rgba(th.background, 0.0f));
            dl->PushClipRect(a0, a1, true);
            const ArtTexture& tex = art[static_cast<std::size_t>(i)];
            if (tex.id) {
                // The game's own title screen, fitted inside the panel at 3:2.
                const float pw = a1.x - a0.x, ph = a1.y - a0.y;
                const float scale = std::min(pw / tex.w, ph / tex.h);
                const float w2 = tex.w * scale * 0.5f, h2 = tex.h * scale * 0.5f;
                const ImVec2 c((a0.x + a1.x) * 0.5f, (a0.y + a1.y) * 0.5f);
                dl->AddImageRounded(static_cast<ImTextureID>(tex.id),
                                    ImVec2(c.x - w2, c.y - h2), ImVec2(c.x + w2, c.y + h2),
                                    ImVec2(0, 0), ImVec2(1, 1), rgba(0xFFFFFF, dim ? 0.5f : 1.0f), px(6));
            } else {
                draw_hyperbola(dl, ImVec2((a0.x + a1.x) * 0.5f, (a0.y + a1.y) * 0.5f),
                               (a1.y - a0.y) * 0.62f, rgba(accent, dim ? 0.35f : 1.0f),
                               rgba(th.accent2, dim ? 0.10f : 0.45f), px(4));
            }
            dl->PopClipRect();
            if (on) dl->AddRect(p0, p1, rgba(th.focus_ring), px(14), 0, px(3));

            float y = a1.y + px(18);
            if (title) ImGui::PushFont(title);
            dl->PushClipRect(ImVec2(p0.x + px(18), y), ImVec2(p1.x - px(14), p1.y), true);
            dl->AddText(nullptr, 0.0f, ImVec2(p0.x + px(20), y), rgba(th.text, dim ? 0.55f : 1.0f),
                        c.game->short_title, nullptr, card_w - px(40));
            const float title_h =
                ImGui::CalcTextSize(c.game->short_title, nullptr, false, card_w - px(40)).y;
            if (title) ImGui::PopFont();
            y += title_h + px(6);
            if (small) ImGui::PushFont(small);
            char line[96];
            std::snprintf(line, sizeof(line), "Game Boy Advance, %s  |  %s", c.game->year,
                          c.game->game_code);
            dl->AddText(ImVec2(p0.x + px(20), y), rgba(th.text_muted), line);
            y += px(30);
            const unsigned chip = c.state == CardState::Ready ? th.good
                                  : c.state == CardState::ComingSoon ? th.text_muted
                                  : c.state == CardState::ReadyToBuild ? th.accent : th.warn;
            const ImVec2 chip_size = ImGui::CalcTextSize(state_text(c.state));
            dl->AddRectFilled(ImVec2(p0.x + px(20), y), ImVec2(p0.x + px(36) + chip_size.x, y + px(26)),
                              rgba(chip, 0.16f), px(13));
            dl->AddText(ImVec2(p0.x + px(28), y + px(4)), rgba(chip), state_text(c.state));
            y += px(38);
            if (on)
                dl->AddText(nullptr, 0.0f, ImVec2(p0.x + px(20), y), rgba(th.text_muted),
                            state_hint(c.state), nullptr, card_w - px(40));
            if (small) ImGui::PopFont();
            dl->PopClipRect();

            // The card's foot: Play, and the game's own page (settings,
            // controls, mods and cheats). Enter / A and Tab / Y do the same.
            if (!dim) {
                const float bh = px(40), by = p1.y - px(14) - bh;
                const float bw = (card_w - px(28 + 10)) * 0.5f;
                struct FootButton { const char* label; const char* keys; bool settings; float x; };
                const FootButton buttons[2] = {
                    {"Play", "Enter / A", false, p0.x + px(14)},
                    {"Settings", "Tab / Y", true, p0.x + px(14) + bw + px(10)},
                };
                for (const FootButton& b : buttons) {
                    ImGui::SetCursorScreenPos(ImVec2(b.x, by));
                    ImGui::PushID(i * 2 + (b.settings ? 1 : 0) + 1000);
                    const bool clicked = ImGui::InvisibleButton("foot", ImVec2(bw, bh));
                    const bool hovered = ImGui::IsItemHovered();
                    ImGui::PopID();
                    const ImVec2 b0(b.x, by), b1(b.x + bw, by + bh);
                    if (b.settings) {
                        dl->AddRectFilled(b0, b1, rgba(th.background, hovered ? 0.95f : 0.7f), px(10));
                        dl->AddRect(b0, b1, rgba(accent, hovered ? 1.0f : 0.6f), px(10), 0, px(1.5f));
                    } else {
                        dl->AddRectFilled(b0, b1, rgba(accent, hovered ? 1.0f : 0.85f), px(10));
                    }
                    if (body) ImGui::PushFont(body);
                    const ImVec2 ls = ImGui::CalcTextSize(b.label);
                    if (body) ImGui::PopFont();
                    if (small) ImGui::PushFont(small);
                    const ImVec2 ks = ImGui::CalcTextSize(b.keys);
                    if (small) ImGui::PopFont();
                    const float total = ls.x + px(10) + ks.x;
                    const float tx = b.x + (bw - total) * 0.5f;
                    const unsigned ink = b.settings ? th.text : th.background;
                    if (body) ImGui::PushFont(body);
                    dl->AddText(ImVec2(tx, by + (bh - ls.y) * 0.5f), rgba(ink), b.label);
                    if (body) ImGui::PopFont();
                    if (small) ImGui::PushFont(small);
                    dl->AddText(ImVec2(tx + ls.x + px(10), by + (bh - ks.y) * 0.5f + px(1)),
                                rgba(ink, 0.65f), b.keys);
                    if (small) ImGui::PopFont();
                    if (clicked) {
                        selected = i;
                        pick(i, b.settings);
                    }
                }
            }
        }

        // Footer: what the keys do, and the last message.
        bool bios_missing = false;
        for (const Card& c : cards)
            if (c.state == CardState::NeedsBios) bios_missing = true;
        if (body) ImGui::PushFont(body);
        const float fy = screen.y - bottom + px(30);
        if (!notice.empty() && SDL_GetTicks() < notice_until)
            dl->AddText(ImVec2(margin, fy), rgba(kGold), notice.c_str());
        else if (bios_missing)
            dl->AddText(ImVec2(margin, fy), rgba(kWarn),
                        "Set-up: drop your Game Boy Advance BIOS (gba_bios.bin) on this window. "
                        "All three games use it.");
        else
            dl->AddText(ImVec2(margin, fy), rgba(kMuted),
                        "Left / Right: choose     Enter or A: play     Tab or Y: settings, "
                        "controls, mods and cheats     Esc or B: quit");
        if (body) ImGui::PopFont();
        if (small) ImGui::PushFont(small);
        const char* legal = "Unofficial fan project. No game files included. Built on gbarecomp by "
                            "Matthew Stanley (mstan).";
        dl->AddText(ImVec2(margin, screen.y - px(30)), rgba(kMuted, 0.7f), legal);
        if (small) ImGui::PopFont();

        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        ImGui::Render();
        int w = 0, h = 0;
        SDL_GL_GetDrawableSize(window, &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(0x0B / 255.f, 0x0B / 255.f, 0x1A / 255.f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
        // Test hooks: after HYPERBOLIC_PICKER_FRAMES frames, save the picture to
        // HYPERBOLIC_PICKER_SHOT (a .bmp) and leave, choosing the game named in
        // HYPERBOLIC_PICKER_PICK if there is one.
        if (const char* frames = std::getenv("HYPERBOLIC_PICKER_FRAMES")) {
            static int left = std::atoi(frames);
            if (--left <= 0 && !done) {
                if (const char* shot = std::getenv("HYPERBOLIC_PICKER_SHOT")) save_bmp(shot, w, h);
                if (const char* want = std::getenv("HYPERBOLIC_PICKER_PICK")) {
                    for (int i = 0; i < n; ++i)
                        if (std::string(want) == cards[static_cast<std::size_t>(i)].game->id)
                            pick(i, false);
                }
                done = true;
            }
        }
    }

    art_stop = true;
    art_worker.join();
    for (ArtTexture& t : art)
        if (t.id) glDeleteTextures(1, &t.id);
    if (icon_tex.id) glDeleteTextures(1, &icon_tex.id);
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext(ctx);
    ImGui::SetCurrentContext(previous);
    for (SDL_GameController* pad : pads) SDL_GameControllerClose(pad);
    SDL_GL_DeleteContext(gl);
    SDL_DestroyWindow(window);
    SDL_QuitSubSystem(SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER);
    return result;
}

#endif
