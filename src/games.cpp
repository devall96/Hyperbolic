// Hyperbolic: the game table (see games.h).
#include "games.h"

#include "games/buu/buus_fury_extended_view.h"
#include "games/log/legacy_extended_view.h"
#include "games/log2/legacy2_extended_view.h"
#include "games/webfoot_audio.h"
#include "runtime.h"

namespace {

// Buu's Fury: mstan's adaptive view (src/games/buu). It stays off unless the
// player turns the Mods feature on; at 240 px the game runs as on the console.
void configure_buu(gbarecomp::RunOptions& opts) {
    opts.mod_owns_adaptive_view = true;
    opts.max_view_width = 480;
    opts.max_resize_view_width = 480;
    opts.resize_driven_view = true;
    opts.extended_view_init = &buus_fury::install_extended_view;
    opts.audio_direct_source = hyperbolic_webfoot_source("buu");
}

// The Legacy of Goku II: mstan's adaptive view (src/games/log2), off by default.
void configure_log2(gbarecomp::RunOptions& opts) {
    opts.mod_owns_adaptive_view = true;
    opts.max_view_width = 480;
    opts.max_resize_view_width = 480;
    opts.resize_driven_view = true;
    opts.extended_view_init = &legacy2::install_extended_view;
    opts.audio_direct_source = hyperbolic_webfoot_source("log2");
}

// The Legacy of Goku: mstan's adaptive view (src/games/log), off by default.
// Scenes without authored margins ask for the native picture with black bars.
void configure_log(gbarecomp::RunOptions& opts) {
    opts.mod_owns_adaptive_view = true;
    opts.max_view_width = 480;
    opts.max_resize_view_width = 480;
    opts.resize_driven_view = true;
    opts.extended_view_init = &legacy::install_extended_view;
    opts.presentation_request = [](gbarecomp::RunOptions::PresentationRequest* request) {
        request->native_view = !legacy::has_authored_view();
        request->black_bars = request->native_view;
    };
}

const HbGame kGames[] = {
    {"log", "Dragon Ball Z: The Legacy of Goku", "The Legacy of Goku", "2002", "ALGE",
     "a3c8c76742f11fc6a3f6e3fcca20992458cac0b5", 0xD47CCFF4u,
     "dragon-ball-z-legacy-of-goku-us", true, true, &configure_log},
    {"log2", "Dragon Ball Z: The Legacy of Goku II", "The Legacy of Goku II", "2003", "ALFE",
     "18e0715dec419f3501c301511530d2edcd590f8b", 0x204142E1u,
     "dragon-ball-z-legacy-of-goku-ii-us", true, true, &configure_log2},
    {"buu", "Dragon Ball Z: Buu's Fury", "Buu's Fury", "2004", "BG3E",
     "f1c4b07554d2a3b1ad2f325307051e775ce68087", 0x01C1707Fu,
     "dragon-ball-z-buus-fury-us", true, false, &configure_buu},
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
