## Hyperbolic 0.1.1

> [!TIP]
> ### ⬇️ Download
> **Windows:** [**Hyperbolic-0.1.1-windows-x64.zip**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.1/Hyperbolic-0.1.1-windows-x64.zip). Unzip it over your 0.1.0 folder (your ROMs, BIOS, saves and settings stay) or anywhere new, then run `Hyperbolic.exe`.
> **Linux and Steam Deck:** [**Hyperbolic-0.1.1-linux-x86_64.AppImage**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.1/Hyperbolic-0.1.1-linux-x86_64.AppImage).
> With **[RecompLauncher](https://recomplauncher.com)** or **[Quiver](https://quiverlauncher.com)**, update Hyperbolic there.

**A fix release from your reports.** Thank you to everyone who wrote in from RecompLauncher and Quiver.

### 🔧 What's fixed
- **The left stick moves you.** Until now only the D-pad did. The stick is on by default for every controller, including the ones you had already set up (once: if you clear it afterwards, it stays cleared). The D-pad still works as before.
- **Rebind your controls under RecompLauncher.** RecompLauncher starts each game straight away, so the page where controls are rebound was out of reach. Turn on **Controls page before play** on the game's page in RecompLauncher (under *Game*): Hyperbolic's settings page opens first, with **Configure** for the controller and keyboard and the stick's dead zone, then press **Play**.
- **Widescreen is easy to find.** It's now a **Widescreen** row on the settings page (Display), and the in-game menu row is called **Widescreen** (Off / On) instead of *View mode*. It's still experimental and off by default.

Nothing else changes: the game code, sound and picture are the same as 0.1.0, and the games don't need building again.

### How it was tested
On Windows 11: the settings page's new row on screen, the stick bindings with a test program (a 0.1.0 `input.ini` gets the stick, a clear made afterwards is kept, a new file has it), and the Windows package's audit. The Linux AppImage is built and started on seven distributions by the project's CI. Not tested yet: the stick in play on a real controller, and the new RecompLauncher setting inside RecompLauncher itself. Please report anything odd.

### Known limits
The same as 0.1.0: only the opening of each game has been run, widescreen has open reports upstream, and a controller can need one click on the window before it responds.

> [!IMPORTANT]
> **Made with AI.** Written by Claude (Anthropic) through Claude Code, directed and tested by [devall96](https://github.com/devall96). Bring your own ROMs and BIOS: no game files, and no code or data from any game, are included. Not affiliated with the games' owners or publishers, or with Nintendo. Non-commercial use only (gbarecomp is PolyForm Noncommercial 1.0.0).
