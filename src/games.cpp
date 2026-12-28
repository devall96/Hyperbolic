// Hyperbolic: the game table (see games.h).
#include "games.h"

#include "games/buu/buus_fury_extended_view.h"
#include "games/log/legacy_extended_view.h"
#include "games/log2/legacy2_extended_view.h"
#include "games/webfoot_audio.h"
#include "runtime.h"
#include "view_config.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace {

// Outdoor places narrower than the wide view: the picture takes their width,
// and the space beside it gets the side bars (blurred by default).
template <int (*Width)()>
void fit_narrow_scene(gbarecomp::ViewGeometry* geometry, int, int) {
    // A flash or a fade can look like another scene for a few frames. The picture
    // gets narrower only when that lasts; it gets wider at once.
    static int shown = 0, wanted = 0, asked = 0;
    const int now = Width();
    const auto rank = [](int width) { return width == 0 ? 481 : width; };
    asked = now == wanted ? asked + 1 : 0;
    wanted = now;
    // (The engine asks twice per frame.)
    if (rank(now) >= rank(shown) || asked >= 12) shown = now;
    const int width = shown;
    if (width >= 240 && static_cast<std::uint32_t>(width) < geometry->width)
        *geometry = gbarecomp::resolve_view_geometry(width, 480, false, 480);
}

// Buu's Fury: mstan's adaptive view (src/games/buu). It stays off unless the
// player turns the Mods feature on; at 240 px the game runs as on the console.
void configure_buu(gbarecomp::RunOptions& opts) {
    opts.mod_owns_adaptive_view = false;   // Display > Widescreen decides (config.ini adaptive_view)
    opts.max_view_width = 480;
    opts.max_resize_view_width = 480;
    opts.resize_driven_view = true;
    opts.extended_view_init = &buus_fury::install_extended_view;
    opts.view_geometry = &fit_narrow_scene<&buus_fury::narrow_scene_width>;
    opts.audio_direct_source = hyperbolic_webfoot_source("buu");
    // The same lost HBlank on the flying map as in The Legacy of Goku II, below.
    opts.irq_first = 0x0002;   // HBlank
    opts.irq_held = 0x0400;    // DMA2 (sound)
}

// The Legacy of Goku II: mstan's adaptive view (src/games/log2), off by default.
void configure_log2(gbarecomp::RunOptions& opts) {
    opts.mod_owns_adaptive_view = false;   // Display > Widescreen decides (config.ini adaptive_view)
    opts.max_view_width = 480;
    opts.max_resize_view_width = 480;
    opts.resize_driven_view = true;
    opts.extended_view_init = &legacy2::install_extended_view;
    opts.view_geometry = &fit_narrow_scene<&legacy2::narrow_scene_width>;
    opts.audio_direct_source = hyperbolic_webfoot_source("log2");
    // The game's handler (0x03000824) acknowledges all pending interrupts but
    // serves the sound one first, so an HBlank that arrives with it is lost and
    // the flying map draws that row with the wrong ground: a line that climbs
    // the screen. Serve HBlank first; the sound interrupt follows right after.
    opts.irq_first = 0x0002;   // HBlank
    opts.irq_held = 0x0400;    // DMA2 (sound)
}

// The Legacy of Goku: mstan's adaptive view (src/games/log), off by default.
// Scenes without authored margins (title, menus, single-screen rooms) ask for the
// native picture with the player's side bars beside it.
void configure_log(gbarecomp::RunOptions& opts) {
    opts.mod_owns_adaptive_view = false;   // Display > Widescreen decides (config.ini adaptive_view)
    opts.max_view_width = 480;
    opts.max_resize_view_width = 480;
    opts.resize_driven_view = true;
    opts.extended_view_init = &legacy::install_extended_view;
    opts.stick_four_way = true;            // this game has no diagonal walking; the other two do
    opts.audio_direct_source = hyperbolic_webfoot_source("log");
    opts.presentation_request = [](gbarecomp::RunOptions::PresentationRequest* request) {
        // The game's own fades begin with a frame or two that fit no map: the
        // picture stays as it is until that has lasted a moment.
        static int without = 0;
        without = legacy::has_authored_view() ? 0 : std::min(without + 1, 100);
        request->native_view = without >= 4;
        request->black_bars = false;
    };
}

// The Legacy of Goku: royal-blue text boxes with yellow lettering, the orange
// of the HUD's lightning mark.
constexpr HbTheme kThemeLog = {
    0x05082B, 0x0A1150, 0x0E1A78, 0x1626A0, 0x152292, 0x1D30B8, 0x3C58E0,
    0xF8D830, 0xC8A410, 0x05082B, 0xF08828, 0xF4F6FF, 0xA4B0E8, 0x80E8A0, 0xF0A060, 0xFFF080,
};
// The Legacy of Goku II: steel-blue menu panels on a violet starfield, gold
// markers, the pale cyan of its frames.
constexpr HbTheme kThemeLog2 = {
    0x160A2E, 0x241048, 0x22406C, 0x2C5488, 0x2A4C7C, 0x386498, 0x68A8E0,
    0xF0B428, 0xC08810, 0x160A2E, 0x70D0F8, 0xEEF4FF, 0xA8B8D8, 0x80E8B0, 0xF09868, 0xFFE070,
};
// Buu's Fury: green scan-line text boxes in gold frames, with the pink of its
// title screen as the second colour.
constexpr HbTheme kThemeBuu = {
    0x08140A, 0x102414, 0x163A1C, 0x1E4C26, 0x1C4422, 0x285C30, 0xC8A020,
    0xF4C828, 0xC09810, 0x08140A, 0xF878B8, 0xF2F6E4, 0xA8C0A0, 0x90F0A0, 0xF0A070, 0xFFE880,
};

const HbGame kGames[] = {
    {"log", "Dragon Ball Z: The Legacy of Goku", "The Legacy of Goku", "2002", "ALGE",
     "a3c8c76742f11fc6a3f6e3fcca20992458cac0b5", 0xD47CCFF4u,
     "dragon-ball-z-legacy-of-goku-us", true, true, &configure_log, kThemeLog},
    {"log2", "Dragon Ball Z: The Legacy of Goku II", "The Legacy of Goku II", "2003", "ALFE",
     "18e0715dec419f3501c301511530d2edcd590f8b", 0x204142E1u,
     "dragon-ball-z-legacy-of-goku-ii-us", true, true, &configure_log2, kThemeLog2},
    {"buu", "Dragon Ball Z: Buu's Fury", "Buu's Fury", "2004", "BG3E",
     "f1c4b07554d2a3b1ad2f325307051e775ce68087", 0x01C1707Fu,
     "dragon-ball-z-buus-fury-us", true, true, &configure_buu, kThemeBuu},
};

}  // namespace

const HbGame* hb_games() { return kGames; }
std::size_t hb_game_count() { return sizeof(kGames) / sizeof(kGames[0]); }

const HbGame* hb_find_game(const std::string& id) {
    for (const HbGame& g : kGames)
        if (id == g.id) return &g;
    return nullptr;
}

const HbGame* hb_game_for_sha1(const std::string& sha1) {
    for (const HbGame& g : kGames)
        if (sha1 == g.sha1) return &g;
    return nullptr;
}

std::string hb_theme_string(const HbTheme& t) {
    char buf[640];
    std::snprintf(buf, sizeof(buf),
                  "gba;background=#%06X;background2=#%06X;panel=#%06X;panel_hovered=#%06X"
                  ";control=#%06X;control_hovered=#%06X;border=#%06X"
                  ";accent=#%06X;accent_dim=#%06X;accent_text=#%06X;accent2=#%06X"
                  ";text=#%06X;text_muted=#%06X;good=#%06X;warn=#%06X;focus_ring=#%06X"
                  ";scanlines=0;row_height=52;font_body=20;font_title=40;font_small=14",
                  t.background, t.background2, t.panel, t.panel_hovered, t.control,
                  t.control_hovered, t.border, t.accent, t.accent_dim, t.accent_text, t.accent2,
                  t.text, t.text_muted, t.good, t.warn, t.focus_ring);
    return buf;
}

std::string hb_game_config(const HbGame& game) {
    return std::string("games/") + game.id + "/game.toml";
}
std::string hb_game_save(const HbGame& game) {
    return std::string("saves/") + game.id + "/" + game.id + ".sav";
}
std::string hb_game_states(const HbGame& game) {
    return std::string("saves/") + game.id + "/states";
}
std::string hb_game_rom_cfg(const HbGame& game) {
    return std::string("rom_") + game.id + ".cfg";
}
