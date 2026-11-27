# Hyperbolic

**Hyperbolic** plays three Game Boy Advance action RPGs on Windows from one launcher, as **static recompilations**:
each game's code is translated ahead of time into a native PC program with
[gbarecomp](https://github.com/mstan/gbarecomp), from **your own ROM**, on your PC.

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
> is made from your ROM on your PC, the first time you start that game. Please don't post ROMs, BIOS files or
> anything taken from them here.

> [!IMPORTANT]
> **Made with AI.** Hyperbolic's own code, its changes to gbarecomp and recomp-ui, the icon and this page were
> written by Claude, Anthropic's AI, through Claude Code. A human, [devall96](https://github.com/devall96), directs
> it and tests the builds, but no human reviews the code line by line. If you don't want to run code written that
> way, don't run this.

> [!WARNING]
> **Very early.** Nothing is released yet. All three games start and reach play in scripted test runs of a few
> minutes each; none has been played through, and sound, saves and controllers are not checked yet.

> [!NOTE]
> **Not official.** Hyperbolic is a fan project. It isn't made by, affiliated with or endorsed by the games' owners
> or publishers, by Nintendo, or by the authors of gbarecomp.

## How it works

- **One program, three games.** `Hyperbolic.exe` opens a picker. Choosing a game starts it as its own process, and
  the picker comes back when you close the game. Settings, controls and the optional BIOS are shared; each game has
  its own ROM, saves and save states.
- **Your files are identified by their SHA-1.** Drop a `.gba` file or the BIOS on the picker, or put ROMs in the
  `roms` folder; Hyperbolic works out which game each one is. Only the USA releases listed below are supported.
- **The game is built on your PC.** The first time you start a game, Hyperbolic recompiles your ROM and compiles the
  result into a module (`native\<game>-cart.dll`) with the game kit that comes with it (the recompiler and the
  [Zig](https://ziglang.org) C++ compiler). This takes a few minutes, once per game. It is built again only when an
  update changes the recompiler or the game's function map.
- **The three games are never linked into one program.** Each is its own module, loaded by its own process.
- **Your Game Boy Advance BIOS is required, once.** All three games run on the real BIOS, from a dump of your own
  console (`gba_bios.bin`). Drop it on the picker, or put it in the `bios` folder; Hyperbolic recompiles it once
  into `native\gba-bios.dll`, which the three games share. Without it no game starts.

| ROM | SHA-1 |
| --- | --- |
| *Dragon Ball Z - The Legacy of Goku* (USA) | `a3c8c76742f11fc6a3f6e3fcca20992458cac0b5` |
| *Dragon Ball Z - The Legacy of Goku II* (USA) | `18e0715dec419f3501c301511530d2edcd590f8b` |
| *Dragon Ball Z - Buu's Fury* (USA) | `f1c4b07554d2a3b1ad2f325307051e775ce68087` |
| Game Boy Advance BIOS | `300c20df6731a33952ded8c436f7f186d25d3492` |

## Your data

- Nothing is sent anywhere: no accounts, no telemetry, no update checks.
- Saves are in `saves\<game>`, settings in `config.ini` and `keybinds.ini`, the game built from your ROM in
  `native`. All of it stays next to `Hyperbolic.exe`.

## Building it

Hyperbolic builds without any ROM. On Windows with [MSYS2](https://www.msys2.org) MINGW64
(`mingw-w64-x86_64-toolchain cmake ninja SDL2`) and Python 3:

```powershell
git clone --recurse-submodules <this repository>
cd Hyperbolic
$env:PATH = "C:\msys64\mingw64\bin;$env:PATH"
python tools\zig_toolchain.py --platform windows --dest tools\toolchain-cache\zig-windows
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
build\Hyperbolic.exe
```

`tools\zig_toolchain.py` downloads Zig 0.17.1 from ziglang.org (100 MB), checks its SHA-256 and trims it to what the
game kit needs. `Hyperbolic.exe --kit-selftest` checks the kit without a ROM, `--list-games` prints the supported
ROMs, `--play buu` (or `log`, `log2`) starts one game, and `--game <rom>` starts straight into the game a ROM
belongs to. `python tools\smoke_run.py --rom <rom>` runs a game with scripted button presses and saves a contact
sheet of what it showed.

## Layout

- `src/` Hyperbolic's own code: the picker, the per-game start, and building a game from a ROM.
- `src/games/<game>/` and `games/<game>/game.toml`: each game's view code and function map, from mstan's ports.
- `mods/preloaded/` cheats and view features (all off by default), from mstan's ports.
- `gbarecomp/`, `recomp-ui/` submodules: [devall96/gbarecomp](https://github.com/devall96/gbarecomp) and
  [devall96/recomp-ui](https://github.com/devall96/recomp-ui), forks of mstan's repositories.

## Credits

- **[Matthew Stanley (mstan)](https://github.com/mstan)**: gbarecomp, recomp-ui and the three ports Hyperbolic
  starts from. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for exactly which files are his.
- **[devall96](https://github.com/devall96)**: the idea, the direction and the testing.
- **Claude** (Anthropic), through Claude Code: Hyperbolic's own code, art and documentation.
- Font: [Fredoka](https://github.com/hafontia/Fredoka-One) (SIL OFL 1.1).

*Dragon Ball Z* and the three games are the property of their respective owners. Game Boy Advance is a trademark of
Nintendo. Hyperbolic is not affiliated with any of them.

## License

Hyperbolic's own code is [MIT](LICENSE). It is built on gbarecomp, and includes files from mstan's ports, which are
under the [PolyForm Noncommercial License 1.0.0](https://polyformproject.org/licenses/noncommercial/1.0.0), so
**Hyperbolic as a whole is for non-commercial use only.**
