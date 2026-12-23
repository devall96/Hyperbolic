// Hyperbolic: log file and the checks a --game start makes before booting.
#pragma once

#include <string>

#include "games.h"

// Exit codes for a --game start (RecompLauncher shows a message for each; see
// recomplauncher.json "exit_codes"). Without --game none of these are used.
enum HyperbolicExit {
    kExitRomMissing = 20,      // the ROM file could not be opened
    kExitZipWithoutRom = 21,   // a .zip with no .gba file inside
    kExitWrongRom = 23,        // not this game's supported ROM (another game, region or file)
    kExitBiosMissing = 24,     // no Game Boy Advance BIOS (the retail dump) has been set up
    kExitBuildFailed = 25,     // building the game from the ROM failed (see native/build.log)
    kExitKitMissing = 26,      // the game kit (recompiler and compiler) is missing
    kExitBuildClosed = 27,     // the player closed the window while the game was being built
    kExitBuildBlocked = 28,    // Windows or security software blocked a part of the build
};

// Sends stdout and stderr to <exe dir>/logs/hyperbolic.log, keeping the last
// five runs (hyperbolic.1.log ... hyperbolic.4.log), when the program has no
// console or redirect of its own (started from Explorer or a launcher) or runs
// under RecompLauncher. A console or a redirect keeps its output as before.
void hyperbolic_start_log(const std::string& exe_dir);

// For a --game start, before the game boots: reads the ROM (a .gba, or a .zip
// holding one, which is unpacked into roms/ and `rom_path` pointed at it) and
// checks by SHA-1 that it is `game`'s supported release. Returns 0, or one of
// the exit codes above after printing why. `rom_sha1`, when given, gets the
// ROM's SHA-1 (lower-case hex).
int hyperbolic_check_game(std::string& rom_path, const std::string& exe_dir,
                          const HbGame& game, std::string* rom_sha1 = nullptr);

// The player's Game Boy Advance BIOS. All three games need it: it is recompiled
// once into a module they share. Looked for in bios/gba_bios.bin, then where
// the player pointed (bios.cfg). hyperbolic_find_bios returns whatever is
// there; hyperbolic_retail_bios returns it only when it is the retail dump
// (SHA-1 300c20df6731a33952ded8c436f7f186d25d3492), else an empty string.
std::string hyperbolic_find_bios(const std::string& exe_dir);
std::string hyperbolic_retail_bios(const std::string& exe_dir);
// True when `path` is the retail BIOS dump.
bool hyperbolic_is_retail_bios(const std::string& path);
// Remembers `path` as the player's BIOS (bios.cfg, shared by the three games).
void hyperbolic_remember_bios(const std::string& exe_dir, const std::string& path);

// SHA-1 of a file (lower-case hex), empty when it can't be read.
std::string hyperbolic_file_sha1(const std::string& path);
