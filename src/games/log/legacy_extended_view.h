#pragma once

#include <cstdint>

namespace legacy {

bool has_authored_view();

// In a map of a single screen, where the player walks around.
bool in_single_screen_room();

void install_extended_view(std::uint32_t extra_left,
                           std::uint32_t extra_right);

}  // namespace legacy
