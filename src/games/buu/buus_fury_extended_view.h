#pragma once

#include <cstdint>

namespace buus_fury {

void install_extended_view(std::uint32_t extra_left,
                           std::uint32_t extra_right);

// The picture width an outdoor map narrower than the wide view asks for, or 0.
int narrow_scene_width();

}  // namespace buus_fury
