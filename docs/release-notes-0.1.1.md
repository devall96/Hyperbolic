## Hyperbolic 0.1.1

> [!TIP]
> ### ⬇️ Download
> **Windows:** [**Hyperbolic-0.1.1-windows-x64.zip**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.1/Hyperbolic-0.1.1-windows-x64.zip). Unzip it over your 0.1.0 folder (your ROMs, BIOS, saves and settings stay) or anywhere new, then run `Hyperbolic.exe`.
> **Linux and Steam Deck:** [**Hyperbolic-0.1.1-linux-x86_64.AppImage**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.1/Hyperbolic-0.1.1-linux-x86_64.AppImage).
> **Mac (Apple Silicon, macOS 15 or newer):** [**hyperbolic-0.1.1-macos-arm64.zip**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.1/hyperbolic-0.1.1-macos-arm64.zip). Open it and move `Hyperbolic.app` to Applications. It isn't notarized by Apple, so the first time choose *Open Anyway* in *System Settings → Privacy & Security* ([Mac guide](https://github.com/devall96/Hyperbolic/blob/main/docs/macos.md)).
> With **[RecompLauncher](https://recomplauncher.com)** or **[Quiver](https://quiverlauncher.com)**, update Hyperbolic there.

**A fix release from your reports, now on Macs too.** Thank you to everyone who wrote in from RecompLauncher and Quiver.

### 🔧 What's fixed
- **The left stick moves you.** Until now only the D-pad did. The stick is on by default for every controller, including the ones you had already set up (once: if you clear it afterwards, it stays cleared). The D-pad still works as before.
- **Rebind your controls under RecompLauncher.** RecompLauncher starts each game straight away, so the page where controls are rebound was out of reach. Turn on **Controls page before play** on the game's page in RecompLauncher (under *Game*): Hyperbolic's settings page opens first, with **Configure** for the controller and keyboard and the stick's dead zone, then press **Play**.
- **Widescreen is easy to find.** It's now a **Widescreen** row on the settings page (Display), and the in-game menu row is called **Widescreen** (Off / On) instead of *View mode*. It's still experimental and off by default.

Nothing else changes: the game code, sound and picture are the same as 0.1.0, and the games don't need building again.

### 🍎 New: Hyperbolic on a Mac
Hyperbolic now runs natively on Apple Silicon Macs (M1 or newer, macOS 15 or newer), from one `Hyperbolic.app`. As on Windows and Linux, the download holds no code from any game: the first start of each game builds it from your ROM on your Mac, with the recompiler and compiler inside the app (all three games and the BIOS take about half a minute on an M4). You don't need Xcode. Your saves and settings live in `~/Library/Application Support/Hyperbolic`. RecompLauncher and Quiver can install and start it on a Mac too.

### How it was tested
On Windows 11: the settings page's new row on screen, the stick bindings with a test program (a 0.1.0 `input.ini` gets the stick, a clear made afterwards is kept, a new file has it), and the Windows package's audit. The Linux AppImage is built and started on seven distributions by the project's CI. The Mac app: all three games built from their ROMs and run to their title screens on an M4 MacBook Air, started from Finder, the way RecompLauncher and Quiver start it (not yet inside those launchers themselves), and from a quarantined, read-only download; its package passed the same audit against the ROMs and BIOS. Not tested yet: the stick in play on a real controller, any controller on a Mac, and the new RecompLauncher setting inside RecompLauncher itself. Please report anything odd.

### Known limits
The same as 0.1.0: only the opening of each game has been run, widescreen has open reports upstream, and a controller can need one click on the window before it responds.

> [!IMPORTANT]
> **Made with AI.** Written by Claude (Anthropic) through Claude Code, directed and tested by [devall96](https://github.com/devall96). Bring your own ROMs and BIOS: no game files, and no code or data from any game, are included. Not affiliated with the games' owners or publishers, or with Nintendo. Non-commercial use only (gbarecomp is PolyForm Noncommercial 1.0.0).
