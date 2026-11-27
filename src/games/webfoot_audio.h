#pragma once

namespace gba { class ExternalDirectSource; }

// The native mixer for a game's sound engine ("Enhanced audio" in the menus),
// or null when the game has none yet. `game_id` is "buu", "log2" or "log".
gba::ExternalDirectSource* hyperbolic_webfoot_source(const char* game_id);
