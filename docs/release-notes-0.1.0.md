## Hyperbolic 0.1.0

> [!TIP]
> ### ⬇️ Download
> **Windows:** [**Hyperbolic-0.1.0-windows-x64.zip**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.0/Hyperbolic-0.1.0-windows-x64.zip). Unzip it anywhere you can write to, add your ROMs and BIOS, run `Hyperbolic.exe`.
> Windows only for now. With **[RecompLauncher](https://recomplauncher.com)**: install Hyperbolic there, pick each game's ROM on its setup screen, and the three games show up as three tiles.

**The first release.** Hyperbolic plays *Dragon Ball Z: The Legacy of Goku*, *The Legacy of Goku II* and *Buu's Fury* on Windows from one launcher, as static recompilations built from **your own ROMs and BIOS, on your PC**. It stands on [Matthew Stanley's](https://github.com/mstan) gbarecomp, recomp-ui and his ports of all three games.

### 🎮 What's in it
- **One launcher for three games.** Drop your BIOS and `.gba` files on the window; Hyperbolic works out which is which by SHA-1. Settings and controls are shared, saves are per game.
- **Each game built on your PC.** The first start of a game recompiles your ROM and compiles it with the game kit in the download (a minute or two, once). The download holds no code, art or sound from any game or from the BIOS, and every package is checked for that before release.
- **Enhanced audio** for all three, music and effects: a new floating-point mixer for the games' own sound engine, with clean resampling and cleaned-up samples. One switch in the Audio menu.
- **Upscaling** (HQ2x, HQ3x, HQ4x) that redraws the pixel art with smooth edges, window scale, borderless or exclusive fullscreen at your display's own resolution, integer scaling, sharp bilinear, scanlines, LCD grid, ghosting, and blurred or black side bars.
- **Save states, rewind and fast-forward.**
- **Widescreen (experimental)**, a switch in the in-game Display menu, and **cheats** on each game's CHEATS page, from mstan's ports plus new cheats for the first two games. All off by default.
- **Each game in its own colours**, in the picker, the settings page and the in-game menu, with a card picture made from your ROM.
- **Smoother frame pacing** than the engine it is built on: a fault that held a picture for 33 ms at scene loads is fixed.

### Known limits
- **Only the opening of each game has been run**, mostly by scripted tests, on one Windows 11 PC. Nobody has played any of the three through on Hyperbolic. Reports are very welcome.
- Saves, save states, rewind and controllers are built in but have had little or no testing.
- *The Legacy of Goku* holds one picture for 50 ms once at start-up and one for 33 ms as the title appears.
- Widescreen has open reports upstream (dialogue text cut off in *Buu's Fury*, stalls entering areas in *The Legacy of Goku II*).
- A controller can need one click on the Hyperbolic window before it responds.
- Cheats can change your save.
- Hyperbolic needs a folder it can write to (not *Program Files*). If a build fails, `native\build.log` says why, and `Hyperbolic.exe --kit-selftest` checks the compiler without a ROM. Please send both with a bug report.

> [!IMPORTANT]
> **Made with AI.** Written by Claude (Anthropic) through Claude Code, directed and tested by [devall96](https://github.com/devall96). Bring your own ROMs and BIOS: no game files, and no code or data from any game, are included. Not affiliated with the games' owners or publishers, or with Nintendo. Non-commercial use only (gbarecomp is PolyForm Noncommercial 1.0.0).
