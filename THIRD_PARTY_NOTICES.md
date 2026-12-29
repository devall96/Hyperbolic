# Third-party notices

Hyperbolic's own code is MIT-licensed (see `LICENSE`). It is built on, and includes, the following work. Because
gbarecomp and the files from mstan's ports are under the PolyForm Noncommercial License, **Hyperbolic as a whole is
for non-commercial use only.**

## Matthew Stanley (mstan)

Copyright (c) 2026 Matthew Stanley (https://1379.tech)

| Work | Where it is in Hyperbolic | Licence |
| --- | --- | --- |
| [gbarecomp](https://github.com/mstan/gbarecomp): the static recompiler, runtime, PPU, audio and host window. Hyperbolic's changes are in [devall96/gbarecomp](https://github.com/devall96/gbarecomp). | `gbarecomp/` (submodule) | [PolyForm Noncommercial 1.0.0](https://polyformproject.org/licenses/noncommercial/1.0.0), with the additional permissions in `gbarecomp/PERMISSIONS.md` |
| [recomp-ui](https://github.com/mstan/recomp-ui): the launcher pages and the in-game menu. Hyperbolic's changes are in [devall96/recomp-ui](https://github.com/devall96/recomp-ui). | `recomp-ui/` (submodule) | MIT |
| [DragonBallZBuusFuryRecomp](https://github.com/mstan/DragonBallZBuusFuryRecomp) v0.0.10 (commit `f169621`): the game's function map and code copies, the adaptive view code (`buus_fury_extended_view.cpp` from v0.0.13, commit `d01d5d6`), and the cheat and view mod packages. | `games/buu/game.toml` (paths, window title and starting screen colours changed), `games/buu/CHEATS.md`, `src/games/buu/` (the rules for banner, text boxes and health bars, the map reading, flying map, scenery and framing in `buus_fury_extended_view.cpp` changed; the changes are marked there), `mods/preloaded/packages/dragon-ball-z-buus-fury.*` (the adaptive view is off by default here) | PolyForm Noncommercial 1.0.0 (`games/buu/LICENSE-mstan-PolyForm-NC.md`), with the additional permissions in `games/buu/PERMISSIONS-mstan.md`; the mod packages say MIT in their manifests |
| [DragonBallZLegacyofGokuIIRecomp](https://github.com/mstan/DragonBallZLegacyofGokuIIRecomp) v0.0.6 (commit `bddd4fd`): the game's function map and code copies, the adaptive view code and its mod package. | `games/log2/game.toml` (paths, window title and starting screen colours changed), `src/games/log2/` (the health-bar and text-box rules, the map reading, flying map, scenery and framing in `legacy2_extended_view.cpp` changed; the changes are marked there), `mods/preloaded/packages/dragon-ball-z-legacy-of-goku-ii.*` (off by default here) | PolyForm Noncommercial 1.0.0 (`games/log2/LICENSE-mstan-PolyForm-NC.md`), with the additional permissions in `games/log2/PERMISSIONS-mstan.md` |
| [DragonBallZLegacyOfGokuRecomp](https://github.com/mstan/DragonBallZLegacyOfGokuRecomp) (commit `8923b79`): the game's function map and code copies, the adaptive view code and its mod package. | `games/log/game.toml` (paths, window title and starting screen colours changed), `src/games/log/` (the health-bar rule, the map reading and the framing at map edges in `legacy_extended_view.cpp` changed; the changes are marked there), `mods/preloaded/packages/dragon-ball-z-legacy-of-goku.*` (off by default here) | PolyForm Noncommercial 1.0.0 (`games/log/LICENSE-mstan-PolyForm-NC.md`), with the additional permissions in `games/log/PERMISSIONS-mstan.md` |

## Other components

| Component | Used for | Licence |
| --- | --- | --- |
| [TempleFrog](https://github.com/devall96/TempleFrog) by devall96 | The layout of this project, building a game from the player's ROM, the packaging and performance tools | MIT |
| [SDL2](https://libsdl.org) | Window, input, audio | zlib |
| [hqx](https://github.com/grom358/hqx) (commit `a1c7d41`, via gbarecomp `third_party/hqx`) | Graphics > Upscaling (HQ2x, HQ3x, HQ4x) | LGPL-2.1-or-later. Built unchanged as the separate `gbarecomp-hqx.dll`, which you may replace with your own build; its complete source, build file and licence are in `third-party/hqx` next to the program |
| MinGW-w64 runtime (`libstdc++-6.dll`, `libgcc_s_seh-1.dll`, `libwinpthread-1.dll`) | C++ runtime | GPL-3.0 with the GCC Runtime Library Exception; winpthreads: MIT/BSD |
| [Dear ImGui](https://github.com/ocornut/imgui) (inside recomp-ui) | UI drawing | MIT |
| [Kanit](https://github.com/cadsondemak/kanit) by Cadson Demak | Menu and website text | SIL OFL 1.1 (`third_party/fonts/Kanit/OFL.txt`) |
| [Bangers](https://github.com/googlefonts/bangers) by Vernon Adams | Titles | SIL OFL 1.1 (`third_party/fonts/Bangers/OFL.txt`) |
| [Zig](https://ziglang.org) 0.17.1 (`gamekit/zig` in a build), with the [LLVM/Clang](https://llvm.org) it is built on | Compiles each game from your ROM on your PC (the game kit) | MIT (Zig); Apache 2.0 with LLVM Exception (LLVM, Clang, libc++ headers) |
| [mingw-w64](https://www.mingw-w64.org) headers and C runtime sources, shipped inside Zig | The C library the game modules are compiled against | ZPL / public domain |

gbarecomp brings its own dependencies (see `gbarecomp/THIRD_PARTY_ATTRIBUTION.md`).

The picker's artwork and the handheld on the Controls page are original: they are drawn by `src/picker.cpp` and
`art/pad/make_pad.py` from geometry alone and contain no game art, product photographs or logos. The icon's
artwork (two energy beams meeting in a burst) was generated with Google Gemini on 28 Nov 2026 to a brief that
excluded text, characters, logos and existing franchises; `art/icon/source/README.md` has the prompt, and
`art/icon/make_icon.py` crops and scales it. The shared launcher library's photograph of the console and its default logo mark
are not shipped.

*Dragon Ball Z* and the three games are the property of their respective owners. Game Boy Advance is a trademark of
Nintendo. Hyperbolic is not affiliated with or endorsed by any of them.
