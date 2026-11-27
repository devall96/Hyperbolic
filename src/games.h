// Hyperbolic: the games it plays. One entry per game; everything that differs
// between them (identity, config, save folder, the game's own view code) hangs
// off this table, and the rest of the program is shared.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace gbarecomp { struct RunOptions; }

struct HbGame {
    const char* id;           // "buu": folder, module and file names
    const char* title;        // full title, as on the cartridge
    const char* short_title;  // for the picker card
    const char* year;         // first release
    const char* game_code;    // cartridge header code
    const char* sha1;         // the one supported ROM (USA), lower-case hex
    std::uint32_t crc32;
    const char* mod_game_id;  // the id mod packages target (mstan's ports use the same)
    bool playable;            // false: shown in the picker as not ready yet
    // The game's config says [bios] hle = false: with the player's retail BIOS
    // it runs on the recompiled BIOS (a BIOS module is built); without one the
    // runtime's BIOS replacements stand in.
    bool lle_bios;
    // Game-specific RunOptions (view code, widths). May be null.
    void (*configure)(gbarecomp::RunOptions& opts);
};

const HbGame* hb_games();
std::size_t hb_game_count();
const HbGame* hb_find_game(const std::string& id);
const HbGame* hb_game_for_sha1(const std::string& sha1);

// Paths relative to Hyperbolic's folder.
std::string hb_game_config(const HbGame& game);    // games/<id>/game.toml
std::string hb_game_save(const HbGame& game);      // saves/<id>/<id>.sav
std::string hb_game_states(const HbGame& game);    // saves/<id>/states
std::string hb_game_rom_cfg(const HbGame& game);   // rom_<id>.cfg: the player's ROM for this game
