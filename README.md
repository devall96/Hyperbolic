# Hyperbolic

<p align="center"><a href="https://ko-fi.com/devall96"><img src="https://img.shields.io/badge/Ko--fi-Support%20my%20work-FF5E5B?logo=ko-fi&logoColor=white" alt="Support me on Ko-fi"></a></p>

<p align="center"><a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a></p>

![Hyperbolic](docs/art/banner.png)

**[Website](https://devall96.github.io/Hyperbolic/)** · **[Releases](https://github.com/devall96/Hyperbolic/releases)** ·
**[Frame times](docs/PERFORMANCE.md)**

**Hyperbolic** brings *Dragon Ball Z: The Legacy of Goku*, *The Legacy of Goku II* and *Buu's Fury* to Windows, Linux, the
Steam Deck and Apple Silicon Macs from one launcher, as **static recompilations** with enhanced audio, HQx upscaling,
widescreen, save states, rewind and controller support. Each game's code is translated ahead of time into a native
program with [gbarecomp](https://github.com/mstan/gbarecomp), built on your computer from **your own ROM**. Bring your own ROMs and
BIOS.

| Game | Year | Game code | Status in Hyperbolic |
| --- | --- | --- | --- |
| *Dragon Ball Z: The Legacy of Goku* (USA) | 2002 | `ALGE` | boots and plays; early |
| *Dragon Ball Z: The Legacy of Goku II* (USA) | 2003 | `ALFE` | boots and plays; early |
| *Dragon Ball Z: Buu's Fury* (USA) | 2004 | `BG3E` | boots and plays; early |

> [!IMPORTANT]
> **Hyperbolic stands on Matthew Stanley's work.** [mstan](https://github.com/mstan) wrote gbarecomp and recomp-ui,
> and made the working ports of all three games that Hyperbolic starts from:
> [Buu's Fury](https://github.com/mstan/DragonBallZBuusFuryRecomp),
> [The Legacy of Goku II](https://github.com/mstan/DragonBallZLegacyofGokuIIRecomp) and
> [The Legacy of Goku](https://github.com/mstan/DragonBallZLegacyOfGokuRecomp). Each game's function map, fixes, view
> code and cheats here come from those ports. If you want one game, well tested and updated often, use his port.
> Hyperbolic adds one launcher for the three, and builds the game code from your ROM instead of shipping it.

> [!CAUTION]
> **No game files are included, and none ever will be**: not in the code, the releases, the issues or the wiki. You
> supply each ROM from a cartridge you own, and the BIOS from your own console. Hyperbolic's downloads hold no code or data made from any game: the code
> is made from your ROM on your computer, the first time you start that game. Please don't post ROMs, BIOS files or
> anything taken from them here.

> [!IMPORTANT]
> **Made with AI.** Hyperbolic's own code, its changes to gbarecomp and recomp-ui, its art and this page were
> written by Claude, Anthropic's AI, through Claude Code. The icon's artwork was generated with Google's Gemini to
> devall96's brief (`art/icon/source`). A human, [devall96](https://github.com/devall96), directs
> it, plays it and tests it, but no human reviews the code line by line. If you don't want to run code written that
> way, don't run this.

> [!WARNING]
> **Early.** All three games start and reach play, but only the opening, the first areas and one more scene of each game
> have been run, mostly by scripts. None has been played through on Hyperbolic. Some parts of the games still run in a
> slower fallback mode and can stutter. Saving and loading, save states and controllers work in the first areas of all
> three games; rewind isn't tested. By hand there have only been short sessions: *The Legacy of Goku II* and
> *Buu's Fury* on Windows and *The Legacy of Goku* on Linux, each with a PS5 controller, and all three on one
> MacBook Air (M4), about 7 minutes each. No controller is confirmed on a Mac yet, and nobody has played it on a Steam Deck.
>
> **Believe it or not, I made this so I could play it!** That's the reason behind nearly all of my projects: I want to
> play these games myself, in a nicer way than I could before. I do play them, but between the holidays and dental work,
> playing them all the way through has had to wait a little. After the holidays, a few other testers and I plan to play
> all three by hand, from start to finish. (devall96)

> [!NOTE]
> **Not official.** Hyperbolic is a fan project. It isn't made by, affiliated with or endorsed by the games' owners
> or publishers, by Nintendo, or by the authors of gbarecomp.

## With RecompLauncher or Quiver

**With [RecompLauncher](https://recomplauncher.com)** (Windows, Linux, the Steam Deck and Macs): install Hyperbolic there and it shows the three games
as three tiles. On each game's setup screen pick your ROM (the .gba, or a .zip with it inside); the launcher checks
it, Hyperbolic builds that game from it (once, a minute or two), and Play starts the game straight away, with
Hyperbolic's settings on the game's page. Put your Game Boy Advance BIOS in the `bios` folder as `gba_bios.bin`
first (next to `Hyperbolic.exe`, in `~/.local/share/Hyperbolic` on Linux, or in the data folder RecompLauncher gives
it on a Mac; the game page's *Game folder* button opens it): all three games need it.
[Quiver Launcher](https://quiverlauncher.com) lists Hyperbolic too. Scripts and shortcuts can start straight into a
game with `Hyperbolic.exe --game <your ROM>` (or `Hyperbolic-<version>-linux-x86_64.AppImage --game <your ROM>`, or on a Mac
`Hyperbolic.app/Contents/MacOS/Hyperbolic --game <your ROM>`).

## On Windows

Download **Hyperbolic-&lt;version&gt;-windows-x64.zip** from the [releases](https://github.com/devall96/Hyperbolic/releases),
unzip it into a folder you can write to (not Program Files) and run `Hyperbolic.exe`. The download isn't signed, so
Windows may warn about it: if you see *Windows protected your PC*, choose *More info*, then *Run anyway*, if you trust
it. **Smart App Control** in Windows 11 refuses unsigned programs it doesn't know, and that includes the game Hyperbolic
builds on your PC, so Hyperbolic can't be played while it is on.

## On Linux and the Steam Deck

Download **Hyperbolic-<version>-linux-x86_64.AppImage** from the [releases](https://github.com/devall96/Hyperbolic/releases),
make it executable (`chmod +x`, or *Properties → Permissions* in your file manager) and run it. Drop your BIOS and
your `.gba` files on the window, as on Windows. It needs a 64-bit distro with glibc 2.28 or newer (Ubuntu 20.04,
Debian 10, Fedora 29, any SteamOS 3 and later) and OpenGL. Hyperbolic runs from `~/.local/share/Hyperbolic`
(or `$HYPERBOLIC_HOME`), where your saves, settings and the games built from your ROMs live; an empty
`portable.txt` next to the AppImage keeps everything in a `Hyperbolic-data` folder beside it instead. On a Steam
Deck, add the AppImage to Steam (*Add a Non-Steam Game*) to play it in Game Mode. Nobody has tried Hyperbolic on a
real Steam Deck yet, so please tell us how it goes.

## On a Mac

On a Mac (Apple Silicon, macOS 15 or newer): download **hyperbolic-&lt;version&gt;-macos-arm64.zip** from the
[releases](https://github.com/devall96/Hyperbolic/releases), open it and move `Hyperbolic.app` to Applications.
Hyperbolic isn't notarized by Apple, so the first time macOS refuses to open it: go to *System Settings → Privacy &
Security*, choose *Open Anyway* next to the message about Hyperbolic and confirm (once per version). Then drop your
BIOS and ROMs on the window. You don't need Xcode. Your saves and settings live in
`~/Library/Application Support/Hyperbolic`; [`docs/macos.md`](docs/macos.md) has the details, launchers and
troubleshooting.

## How it works

- **One program, three games.** `Hyperbolic.exe` opens a picker. Choosing a game starts it as its own process, and
  the picker comes back when you close the game. Settings, controls and the BIOS are shared; each game has
  its own ROM, saves and save states.
- **Your files are identified by their SHA-1.** Drop a `.gba` file or the BIOS on the picker, or put ROMs in the
  `roms` folder; Hyperbolic works out which game each one is. Only the USA releases listed below are supported.
- **The game is built on your computer.** The first time you start a game, Hyperbolic recompiles your ROM and compiles the
  result into a module (`native\<game>-cart.dll`, `.so` on Linux, `.dylib` on a Mac) with the game kit that comes with it (the recompiler and the
  [Zig](https://ziglang.org) C++ compiler). This takes a few minutes, once per game. It is built again only when an
  update changes the recompiler or the game's function map.
- **The three games are never linked into one program.** Each is its own module, loaded by its own process.
- **Your Game Boy Advance BIOS is required, once.** All three games run on the real BIOS, from a dump of your own
  console (`gba_bios.bin`). Drop it on the picker, or put it in the `bios` folder; Hyperbolic recompiles it once
  into `native\gba-bios.dll` (`.so` on Linux, `.dylib` on a Mac), which the three games share. Without it no game starts.

| ROM | SHA-1 |
| --- | --- |
| *Dragon Ball Z - The Legacy of Goku* (USA) | `a3c8c76742f11fc6a3f6e3fcca20992458cac0b5` |
| *Dragon Ball Z - The Legacy of Goku II* (USA) | `18e0715dec419f3501c301511530d2edcd590f8b` |
| *Dragon Ball Z - Buu's Fury* (USA) | `f1c4b07554d2a3b1ad2f325307051e775ce68087` |
| Game Boy Advance BIOS | `300c20df6731a33952ded8c436f7f186d25d3492` |

## What you get

- **Enhanced audio** for all three games, music and effects: a new floating-point mixer for the games' own sound
  engine, with clean resampling and cleaned-up samples, in place of the console's 16 kHz 8-bit mix. One switch.
- **Display:** window scale, HQ2x, HQ3x
  and HQ4x upscaling, integer scaling, sharp bilinear, scanlines, LCD grid and ghosting, and blurred or black side
  bars.
- **Save states, rewind and fast-forward**, and keyboard or controller with rebinding.
- **Widescreen (experimental)**: Display > Widescreen in the in-game menu or on the settings page, off by default. Built
  on mstan's adaptive view for all three games and redone in 0.1.3: maps, flying and the health bar use the whole picture.
- **VSync**, on by default: Display > VSync.
- **Cheats** on each game's CHEATS page, from mstan's ports plus new cheats for the first two games. All off by
  default, and they change your save permanently (see the warning on that page).
- **Each game in its own colours** in the picker, the settings page and the in-game menu. The picture on each card
  is made from your ROM on your computer.
- **Frame times measured, not guessed:** every presented frame of each game's opening route is timed, and changes
  that make the lows or hitches worse fail. See [docs/PERFORMANCE.md](docs/PERFORMANCE.md).

## Your data

- Nothing is sent anywhere: no accounts, no telemetry, no update checks.
- Saves are in `saves\<game>`, settings in `config.ini` and `keybinds.ini`, the game built from your ROM in
  `native`. All of it stays next to `Hyperbolic.exe` (on Linux, in `~/.local/share/Hyperbolic`; on a Mac, in
  `~/Library/Application Support/Hyperbolic`).

## Building it

Hyperbolic builds without any ROM. On Windows with [MSYS2](https://www.msys2.org) MINGW64
(`mingw-w64-x86_64-toolchain cmake ninja sdl2-compat`) and Python 3:

```powershell
git clone --recurse-submodules <this repository>
cd Hyperbolic
$env:PATH = "C:\msys64\mingw64\bin;$env:PATH"
python tools\zig_toolchain.py --platform windows --dest tools\toolchain-cache\zig-windows
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build\Hyperbolic.exe
```

MSYS2's SDL2 is now `sdl2-compat`: its `SDL2.dll` needs `SDL3.dll`, which the build doesn't copy. To start such a build
outside this shell, put `C:\msys64\mingw64\bin\SDL3.dll` beside `Hyperbolic.exe`. The released packages use MSYS2's
last real SDL2 package instead (see `.github/workflows/windows.yml`).

`tools\zig_toolchain.py` downloads Zig 0.17.1 from ziglang.org (100 MB), checks its SHA-256 and trims it to what the
game kit needs. `Hyperbolic.exe --kit-selftest` checks the kit without a ROM, `--list-games` prints the supported
ROMs, `--play buu` (or `log`, `log2`) starts one game, and `--game <rom>` starts straight into the game a ROM
belongs to. `python tools\smoke_run.py --rom <rom>` runs a game with scripted button presses and saves a contact
sheet of what it showed. With `-DHYPERBOLIC_BUILD_TESTS=ON`, `ctest --test-dir build -R game_build` checks the on-PC build
with a stand-in compiler (no ROM needed): refused, stuck or failing compilers, two copies at once, files dated in the
future, a folder that can't be written to and a full disk. `scripts/check.sh` runs the checks that need no full build,
except this one, and lists what it leaves out.

On Linux (`build-essential cmake ninja-build python3 libsdl2-dev libgl-dev zlib1g-dev`, or your distro's
equivalents):

```bash
git clone --recurse-submodules <this repository>
cd Hyperbolic
python3 tools/zig_toolchain.py --platform linux --dest tools/toolchain-cache/zig-linux
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build/Hyperbolic
```

The Linux release is `tools/release_appimage.sh x.y.z`: it builds in an AlmaLinux 8 container with podman
(glibc 2.28, so the AppImage runs on old systems and every Steam Deck) and packs it with
[appimagetool](https://github.com/AppImage/appimagetool) from `tools/appimagetool-x86_64.AppImage`.
`tools/test_appimage_distros.sh <AppImage>` checks it in Ubuntu 20.04/22.04, Debian 11, AlmaLinux 8, Fedora
36/latest and Arch containers: with your ROMs and BIOS it builds the three games with the AppImage's own game kit
and runs each one headless; without them it checks the game kit with `--kit-selftest`; either way it opens the
picker on a virtual 1280x800 display. GitHub Actions does the same without ROMs (`.github/workflows/linux.yml`).

On a Mac, see [`docs/macos.md`](docs/macos.md). The Mac release is `tools/package_macos.sh x.y.z` (also built by
[`.github/workflows/macos.yml`](.github/workflows/macos.yml)). Every package goes through `tools/audit_package.py`,
which refuses ROMs, BIOS files, saves, settings, images made from a ROM, code recompiled from a ROM or the BIOS, and
personal paths.

## Layout

- `src/` Hyperbolic's own code: the picker, the per-game start, and building a game from a ROM.
- `src/games/<game>/` and `games/<game>/game.toml`: each game's view code and function map, from mstan's ports.
- `src/games/webfoot_audio.cpp` the enhanced-audio mixer.
- `mods/preloaded/` cheats and view features (all off by default), from mstan's ports and Hyperbolic's own.
- `docs/` the website (`index.html`, own art only), release notes and the frame-time report.
- `tools/audit_package.py`, `tools/package_release.ps1`, `tools/package_appimage.sh`, `tools/package_macos.sh`: the
  Windows, Linux and Mac release packages and their check for game data (`tools/package_allowlist*.txt`).
- `packaging/linux/`: the AppImage's start script and desktop entry.
- `gbarecomp/`, `recomp-ui/` submodules: [devall96/gbarecomp](https://github.com/devall96/gbarecomp) and
  [devall96/recomp-ui](https://github.com/devall96/recomp-ui), forks of mstan's repositories.

## Credits

- **[Matthew Stanley (mstan)](https://github.com/mstan)**: gbarecomp, recomp-ui and the three ports Hyperbolic
  starts from. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for exactly which files are his.
- **[devall96](https://github.com/devall96)**: the idea, the direction and the testing.
- **Claude** (Anthropic), through Claude Code: Hyperbolic's own code, art and documentation.
- Fonts: [Kanit](https://github.com/cadsondemak/kanit) and [Bangers](https://github.com/googlefonts/bangers)
  (SIL OFL 1.1).

*Dragon Ball Z* and the three games are the property of their respective owners. Game Boy Advance is a trademark of
Nintendo. Hyperbolic is not affiliated with any of them.

## License

Hyperbolic's own code is [MIT](LICENSE). It is built on gbarecomp, and includes files from mstan's ports, which are
under the [PolyForm Noncommercial License 1.0.0](https://polyformproject.org/licenses/noncommercial/1.0.0), so
**Hyperbolic as a whole is for non-commercial use only.**

---

<p align="center"><a href="https://ko-fi.com/devall96"><img src="https://img.shields.io/badge/Support_me_on-Ko--fi-FF5E5B?logo=ko-fi&logoColor=white&style=for-the-badge" alt="Support me on Ko-fi"></a></p>
