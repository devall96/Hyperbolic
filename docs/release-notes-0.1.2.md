## Hyperbolic 0.1.2

> [!TIP]
> ### ⬇️ Download
> **Windows:** [**Hyperbolic-0.1.2-windows-x64.zip**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.2/Hyperbolic-0.1.2-windows-x64.zip). Unzip it over your old folder (your ROMs, BIOS, saves and settings stay) or anywhere new, then run `Hyperbolic.exe`.
> **Linux and Steam Deck:** [**Hyperbolic-0.1.2-linux-x86_64.AppImage**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.2/Hyperbolic-0.1.2-linux-x86_64.AppImage).
> **Mac (Apple Silicon, macOS 15 or newer):** [**hyperbolic-0.1.2-macos-arm64.zip**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.2/hyperbolic-0.1.2-macos-arm64.zip). Open it and move `Hyperbolic.app` to Applications. It isn't notarized by Apple, so the first time choose *Open Anyway* in *System Settings → Privacy & Security* ([Mac guide](https://github.com/devall96/Hyperbolic/blob/main/docs/macos.md)).
> With **[RecompLauncher](https://recomplauncher.com)** or **[Quiver](https://quiverlauncher.com)**, update Hyperbolic there.

**A fix release: Buu's Fury and The Legacy of Goku II no longer close by themselves in two scenes where 0.1.1 did, and "Compiling failed" while a game is being built is handled better.** Thank you to the players who reported them.

### 🔧 What's fixed
- **Two scenes where the program closed by itself.** Both ran in a slow fallback mode that ended the program after a set amount of work, about half a minute of game time.
  - *Buu's Fury*, Goku against Majin Vegeta: the scenes after the first half of the fight. Seen on Linux and on a Mac. Whether it happened depended on how fast you went through the text.
  - *The Legacy of Goku II*, Gohan's bedroom at the start of the chapter: when picking up the Mathbook. Seen on a Mac.

  Both now run as normal game code, and so does the same kind of scene code we found in *The Legacy of Goku*.
- **The fallback mode no longer ends the program just because a scene is long.** The picture and the menu also keep working in scenes where they used to freeze, so you can still save or quit. Parts of all three games still use this mode and can stutter there, and a game can still stop for other reasons, so please report it if one does.
- **The build no longer gives up the first time the compiler is refused.** On one Windows PC the build stopped with *failed to spawn: AccessDenied* (code 25): Windows would not let the compiler in the `gamekit` folder start. Hyperbolic now waits a moment and tries the refused parts again, with fewer compilers at once and at last one at a time. If nothing gets through, it stops after about 15 seconds of waiting. A real compile error still stops the build straight away.
- **If the compiler stays blocked, Hyperbolic says so.** The message says that Windows or security software stopped a program, which one, and which folder to allow. RecompLauncher shows this as code 28; code 25 still means any other failed build.
- **Smart App Control is named when it is the reason.** Then Hyperbolic stops at once instead of trying again (see the known limits).
- **A folder Hyperbolic can't write to gets its own message,** instead of a failed build.
- **Two copies of Hyperbolic no longer get in each other's way** while a game is being built: the second waits for the first. On Linux the same goes for starting the AppImage twice at once.
- **Closing the window while a game is being built stops the compiler too.** The next start builds the game from there.
- **`native/build.log` says more:** which part was refused, the system's error code, and each new try. If a build still fails, please send that file with your report.

**Each game builds itself again once** the first time you start it after this update. Your saves and settings stay.

### How it was tested
**The Buu's Fury fight:** on Linux, 0.1.1 closed in the scenes after the first half in every run with the same button timing; with the fix the fight runs on through both halves and the scenes between them. This used a prepared save and scripted play, not a normal playthrough, and the player who reported it sent no log, so please tell us if it still closes for you. All three games also ran for 9,000 frames without a problem.

**The build fix:** We don't have the PC where this happened, so we can't promise this cures it there: what refused the compiler (security software is our best guess) isn't known. On Linux: a stand-in compiler that is refused three times and then allowed, one that is always refused, and one with a real compile error; and The Legacy of Goku built from its ROM with the real compiler, normally, with the compiler refused for moments during the build, and with it refused throughout. The build test also passed as a Windows program under Wine. Not tested yet: this version on a real Windows PC or on a Mac.

### Known limits
- **Windows may warn about this download or block it,** because it isn't signed. If you see *Windows protected your PC*, choose *More info*, then *Run anyway*, if you trust this download.
- **Smart App Control (Windows 11) blocks Hyperbolic while it is on.** It refuses unsigned programs it doesn't know, and that includes the game Hyperbolic builds on your PC. On our test PC 0.1.1 didn't start at all with it on; a test build of this version opened, but couldn't build a game.
- **Steam Deck: not tested.** The AppImage is made to run there, but nobody has played Hyperbolic on one yet.
- The same as 0.1.1: apart from the fight above, only the opening of each game has been run, widescreen has open reports upstream, and a controller can need one click on the window before it responds.

> [!IMPORTANT]
> **Made with AI.** Written by Claude (Anthropic) through Claude Code, directed and tested by [devall96](https://github.com/devall96). Bring your own ROMs and BIOS: no game files, and no code or data from any game, are included. Not affiliated with the games' owners or publishers, or with Nintendo. Non-commercial use only (gbarecomp is PolyForm Noncommercial 1.0.0).
