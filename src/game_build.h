// Hyperbolic: builds the game from the player's own ROM and BIOS.
//
// A Hyperbolic release carries no code made from the game: the player's ROM
// (and BIOS) are recompiled with the bundled gba_recompile and compiled with
// the bundled compiler into two game modules, which the runtime loads at start
// (gbarecomp/docs/GAME_MODULES.md). This happens once, on the first start or in
// RecompLauncher's setup step, and again only when Hyperbolic's code generator
// changes or the player picks a different file.
#pragma once

#include <functional>
#include <string>

enum class HbModule { Cart, Bios };

// Where the parts live, relative to the program's folder.
struct HbBuildPaths {
    std::string exe_dir;  // Hyperbolic's folder (writable: the AppImage runs from a copy)
    std::string kit_dir;  // <exe_dir>/gamekit: recompiler, module SDK, compiler
    std::string out_dir;  // <exe_dir>/native: the modules and their stamps
    std::string config;   // <exe_dir>/games/<game_id>/game.toml
    std::string game_id;  // "buu", "log2", "log": names the cart module
};
HbBuildPaths hb_build_paths(const std::string& exe_dir, const std::string& game_id);

// True when this Hyperbolic can build modules (the game kit is there).
bool hb_build_kit_present(const HbBuildPaths& paths);

// Path of a module, and whether it exists and was built by this game kit from
// the file with this SHA-1.
std::string hb_module_path(const HbBuildPaths& paths, HbModule which);
bool hb_module_current(const HbBuildPaths& paths, HbModule which, const std::string& sha1);

// Progress: fraction 0..1 of this build and a short line of text (already in
// the player's language).
using HbProgress = std::function<void(float fraction, const std::string& text)>;

// Recompiles `source_path` (the ROM or BIOS, already verified to have SHA-1
// `sha1`) and compiles it into the module. Returns true when the module is in
// place; otherwise false with `error` set. A log of the run is left in
// <out_dir>/build.log. Safe to run from a worker thread.
//
// Only one copy of Hyperbolic builds in a folder at a time; another one waits
// for it. When the system refuses to start the compiler (security software
// does), the refused parts are tried again a few times, at last one by one, and
// so is a compiler that got stuck. `blocked`, when given, is set to true if a
// program was still not allowed to start after that. A cancelled build returns
// false with an empty `error`.
bool hb_build_module(const HbBuildPaths& paths, HbModule which, const std::string& source_path,
                     const std::string& sha1, const HbProgress& progress, std::string* error,
                     bool* blocked = nullptr);

// Ends the running build and the compilers it started. For good: the build window
// was closed and the program is about to quit.
void hb_cancel_build();

// What the player reads when an App Control policy of Windows (Smart App Control)
// refuses `file`: a part of the game kit, or a module that was just built.
std::string hb_app_control_text(const std::string& file);

// Checks the game kit works on this machine without a ROM: compiles a stand-in
// module (one function, SHA-1 "selftest") into <out_dir>/selftest and returns
// its path, or an empty string with `error` set. For CI and bug reports
// (Hyperbolic --kit-selftest).
std::string hb_kit_selftest(const HbBuildPaths& paths, std::string* error);

// The retail GBA BIOS, the only one the BIOS module is built from (gba_bios.toml
// describes that dump). With another dump the runtime's BIOS replacements (HLE)
// stand in, as they do in any build without the recompiled BIOS.
constexpr const char* kHbRetailBiosSha1 = "300c20df6731a33952ded8c436f7f186d25d3492";
