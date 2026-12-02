// Hyperbolic on macOS: run a Hyperbolic.app from a writable data folder.
#pragma once

#include <string>

// When this program runs from inside a Hyperbolic.app (Contents/MacOS), picks
// the data folder, fills it with the files the app ships, points the game kit
// at the bundle and makes the data folder the working directory: the macOS
// counterpart of packaging/linux/AppRun. Returns the path argv[0] should take
// so every "folder of the program" lookup lands in the data folder, or an
// empty string outside a bundle (a dev build keeps its folder as it is).
std::string hyperbolic_macos_enter_data_folder();

// The real executable (not argv[0]), for starting a helper copy of Hyperbolic.
std::string hyperbolic_macos_executable_path();
