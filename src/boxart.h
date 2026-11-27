// Hyperbolic: box art made from the player's own ROMs.
//
// Nothing taken from a game ships with Hyperbolic. Once a game's code has been
// built from the player's ROM, Hyperbolic runs it without a window to its
// title screen and keeps that frame as the game's art
// (assets/img/boxart_<id>.tga next to the program), for the picker card and
// the game's settings page. It exists only on the player's machine.
#pragma once

#include <string>

struct HbGame;

// "assets/img/boxart_<id>.tga", relative to Hyperbolic's folder.
std::string hb_boxart_file(const HbGame& game);
bool hb_boxart_present(const std::string& exe_dir, const HbGame& game);

// Makes the art from `rom` (blocking, about a second). The game's module must
// already be built: the helper never builds one. Returns true when the file
// was written.
bool hb_make_boxart(const std::string& exe_dir, const HbGame& game, const std::string& rom);
