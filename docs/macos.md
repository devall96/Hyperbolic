# Hyperbolic on macOS

Hyperbolic runs natively on Apple Silicon Macs (M1 or newer) with **macOS 15 or newer**. Like the Windows release,
the download holds no code or data from any game: each of your ROMs, and your BIOS, is recompiled and compiled on
your Mac, once, by the game kit inside the app (Hyperbolic's recompiler and the Zig compiler). You don't need Xcode.

Intel Macs aren't supported.

## Installing

1. Download **hyperbolic-&lt;version&gt;-macos-arm64.zip** from the
   [releases](https://github.com/devall96/Hyperbolic/releases) and open it. You get `Hyperbolic.app`.
2. Move `Hyperbolic.app` to Applications (or anywhere) and open it.
3. The first time, macOS stops it: *"Apple could not verify Hyperbolic is free of malware"*. Hyperbolic isn't
   notarized by Apple (that needs a paid Apple Developer membership). Open **System Settings > Privacy &
   Security**, scroll down to the message about Hyperbolic and choose **Open Anyway**, then confirm. You do this
   once for each new version.
4. Drop your BIOS (`gba_bios.bin`) and your `.gba` files on the Hyperbolic window; Hyperbolic works out which file
   is which by its SHA-1. Or put them in the data folder (below): the BIOS in `bios` as `gba_bios.bin`, the ROMs in
   `roms`.
5. Choose a game and press **Enter**.

The first start of a game builds it from your ROM, and the very first also builds the BIOS, which the three games
share. On an M4 the BIOS and all three games together take about half a minute. A game is built again only when an
update changes the recompiler or its function map, or when you give it a different ROM.

Opening the app straight from the Downloads folder works too. macOS then runs it from a read-only copy ("App
Translocation"), so Hyperbolic copies its game kit (about 250 MB) into its data folder once and builds from there.
Moving the app to Applications first avoids that copy.

## Where your data is

Hyperbolic never changes the app itself. Everything it writes goes to one folder:

| Started from | Data folder |
|---|---|
| Finder, the Dock, Quiver Launcher | `~/Library/Application Support/Hyperbolic` |
| RecompLauncher | the folder RecompLauncher gives the game (`RECOMPLAUNCHER_DATA`) |
| With an empty `portable.txt` next to `Hyperbolic.app` | `Hyperbolic-data` beside the app |
| With `HYPERBOLIC_HOME` set | that folder |

In it: `saves/<game>/` (each game's save and save states), `config.ini`, `keybinds.ini` and `hyperbolic.ini`
(settings, shared by the three games), `roms/` and `bios/`, `native/` (the games and BIOS built from your files, and
`build.log`), `logs/` and `mods/`. To get there in Finder: *Go > Go to Folder*, then
`~/Library/Application Support/Hyperbolic`. Delete the folder to start over.

## Launchers

- **[RecompLauncher](https://recomplauncher.com)** picks the macOS zip, shows the three games as three tiles, runs
  Hyperbolic's setup step (building each game from the ROM you pick) and starts `Hyperbolic.app`.
  `recomplauncher.json` lists `Hyperbolic.app` for RecompLauncher 0.90 Beta 55 and newer and
  `Hyperbolic.app/Contents/MacOS/Hyperbolic` for older betas. On a Mac, saves, settings and the *Game folder* button
  point at `{data}`, the only folder RecompLauncher supports there; put your BIOS in its `bios` folder as
  `gba_bios.bin`.
- **[Quiver Launcher](https://quiverlauncher.com)** picks the `-macos-arm64.zip` and starts the app; Hyperbolic
  then opens its own picker and keeps its data in `~/Library/Application Support/Hyperbolic`.

Scripts and shortcuts can start straight into a game:
`/Applications/Hyperbolic.app/Contents/MacOS/Hyperbolic --game <your ROM>`.

## Notes and limits

- **Fullscreen:** *Exclusive* fullscreen behaves like *Borderless* on a Mac. Switching the display's mode brings
  nothing for a 240x160 picture and could leave the screen stuck.
- **Retina:** the games draw at the panel's full resolution. *Integer scaling* and *Sharp bilinear* keep the pixels
  crisp at any window size.
- **Controllers:** connected over USB or Bluetooth, controllers go through SDL and macOS's game controller support.
  None is confirmed to work with Hyperbolic on a Mac yet; reports are welcome.
- **No runtime compiler:** the games are compiled before you play, and the parts that were missed run in a slower
  fallback mode. The Mac build never starts a compiler while you play (that would ask you to install Apple's developer tools).

## Troubleshooting

- **"Hyperbolic is damaged and can't be opened"**, or the app does nothing after *Open Anyway*: the download may be
  incomplete. Download it again. If it still happens, remove the quarantine flag yourself (Terminal):
  `xattr -dr com.apple.quarantine /Applications/Hyperbolic.app`.
- **A game build fails:** send `native/build.log` from the data folder with a bug report.
- **Anything else:** `logs/hyperbolic.log` in the data folder has the last start. Attach it to a bug report.

## Building it on a Mac

With Xcode's command-line tools (`xcode-select --install`) and [Homebrew](https://brew.sh):

```sh
brew install cmake ninja sdl2-compat python
git clone --recurse-submodules https://github.com/devall96/Hyperbolic.git
cd Hyperbolic
python3 tools/zig_toolchain.py --platform macos --dest tools/toolchain-cache/zig-macos
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build/Hyperbolic --kit-selftest
build/Hyperbolic
```

A build run from the `build` folder (not packed as an app) keeps its data there, next to `build/Hyperbolic`.

**Release:** `tools/package_macos.sh <version> --rom-dir <folder with your ROMs> --bios <gba_bios.bin>` makes
`out/release/hyperbolic-<version>-macos-arm64.zip`. It builds SDL2 from gbarecomp's pinned source (no Homebrew
libraries end up in the app), puts the game kit, games' function maps and mods in `Contents/Resources`, runs
`tools/audit_package.py` (which also looks for any slice of the ROMs' and BIOS's bytes; that check needs a Python with
numpy) and signs the app ad hoc. `--no-rom-audit` skips only the byte check. GitHub Actions builds the same zip on an
arm64 runner, without any ROM ([`.github/workflows/macos.yml`](../.github/workflows/macos.yml)), and can attach it to
a release.

A notarized release would need a Developer ID certificate, `codesign --options runtime` with the
`com.apple.security.cs.disable-library-validation` entitlement (Hyperbolic loads the game modules it builds on the
player's Mac) and `xcrun notarytool`.
