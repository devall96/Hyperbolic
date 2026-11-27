// Hyperbolic: the first screen, where the player picks one of the games.
#pragma once

#include <string>

// What the player chose in the picker.
struct HbPick {
    std::string id;         // the game, or empty when the picker was closed
    bool settings = false;  // open the game's settings page instead of starting it
};

// Shows the picker. ROMs dropped on the window, and .gba files found in
// <exe_dir>/roms, are identified by SHA-1 and remembered for their game
// (rom_<id>.cfg). `last_id` is the card to start on (the game just played).
HbPick hb_run_picker(const std::string& exe_dir, const std::string& last_id);

// The ROM remembered for a game (rom_<id>.cfg), or empty. No check of the file.
std::string hb_remembered_rom(const std::string& exe_dir, const std::string& game_id);
void hb_remember_rom(const std::string& exe_dir, const std::string& game_id,
                     const std::string& rom_path);
