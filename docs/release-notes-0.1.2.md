## Hyperbolic 0.1.2

> [!TIP]
> ### ⬇️ Download
> **Windows:** [**Hyperbolic-0.1.2-windows-x64.zip**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.2/Hyperbolic-0.1.2-windows-x64.zip). Unzip it over your old folder (your ROMs, BIOS, saves and settings stay) or anywhere new, then run `Hyperbolic.exe`.
> **Linux and Steam Deck:** [**Hyperbolic-0.1.2-linux-x86_64.AppImage**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.2/Hyperbolic-0.1.2-linux-x86_64.AppImage).
> **Mac (Apple Silicon, macOS 15 or newer):** [**hyperbolic-0.1.2-macos-arm64.zip**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.2/hyperbolic-0.1.2-macos-arm64.zip). Open it and move `Hyperbolic.app` to Applications. It isn't notarized by Apple, so the first time choose *Open Anyway* in *System Settings → Privacy & Security* ([Mac guide](https://github.com/devall96/Hyperbolic/blob/main/docs/macos.md)).
> With **[RecompLauncher](https://recomplauncher.com)** or **[Quiver](https://quiverlauncher.com)**, update Hyperbolic there.

**A fix release: Buu's Fury no longer stops in the Goku against Majin Vegeta fight, and "Compiling failed" while a game is being built is handled better.** Thank you to the players who reported them.

### 🔧 What's fixed
- **Buu's Fury: the program no longer closes during Goku against Majin Vegeta.** After the first half of the fight, the scenes that follow ran in a slow fallback mode that gave up after about 34 seconds and ended the program. Those scenes now run as normal game code, and a long scene in the fallback mode can't end the program any more. The same kind of scene code was added for both Legacy of Goku games.
- **The build no longer gives up the first time the compiler is refused.** On one Windows PC the build stopped with *failed to spawn: AccessDenied* (code 25): Windows would not let the compiler in the `gamekit` folder start. Hyperbolic now waits a moment and tries the refused parts again, with fewer compilers at once and at last one at a time. If nothing gets through, it stops after about 15 seconds of waiting. A real compile error still stops the build straight away.
- **If the compiler stays blocked, Hyperbolic says so.** The message now says that Windows or security software stopped the compiler, and names the folder to allow in it. RecompLauncher shows this as code 28; code 25 still means any other failed build.
- **`native/build.log` says more:** which part was refused, the system's error code, and each new try. If a build still fails, please send that file with your report.

**Each game builds itself again once** the first time you start it after this update. Your saves and settings stay.

### How it was tested
**The Buu's Fury fight:** on Linux, 0.1.1 closed at the same point of the scene every time; with the fix the fight runs on through both halves and the scenes between them. This used a prepared save and scripted play, not a normal playthrough, and the player who reported it sent no log, so please tell us if it still closes for you. All three games also ran for 9,000 frames without a problem.

**The build fix:** We don't have the PC where this happened, so we can't promise this cures it there: what refused the compiler (security software is our best guess) isn't known. On Linux: a stand-in compiler that is refused three times and then allowed, one that is always refused, and one with a real compile error; and The Legacy of Goku built from its ROM with the real compiler, normally, with the compiler refused for moments during the build, and with it refused throughout. The build test also passed as a Windows program under Wine. Not tested yet: this version on a real Windows PC or on a Mac.

### Known limits
The same as 0.1.1: apart from the fight above, only the opening of each game has been run, widescreen has open reports upstream, and a controller can need one click on the window before it responds.

> [!IMPORTANT]
> **Made with AI.** Written by Claude (Anthropic) through Claude Code, directed and tested by [devall96](https://github.com/devall96). Bring your own ROMs and BIOS: no game files, and no code or data from any game, are included. Not affiliated with the games' owners or publishers, or with Nintendo. Non-commercial use only (gbarecomp is PolyForm Noncommercial 1.0.0).
