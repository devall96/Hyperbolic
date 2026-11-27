// Hyperbolic: the window shown while the game is built from the player's ROM
// (src/game_build.h). Without a display, or in a build without the launcher
// UI, progress goes to the log instead.
#pragma once

#include <functional>
#include <string>

#include "game_build.h"
#include "games.h"

// Runs `job` on a worker thread while a small window shows its progress.
// Returns the job's result. On failure the window stays up with the error (and
// where the log is) until the player closes it. `error` gets the job's error;
// it is empty when the player closed the window (the game then just quits).
// `game_title` names the game being built.
bool hb_run_build_screen(const std::function<bool(const HbProgress&, std::string*)>& job,
                         const std::string& game_title, const HbTheme& theme,
                         const std::string& log_path, std::string* error);
