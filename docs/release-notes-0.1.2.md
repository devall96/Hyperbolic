## Hyperbolic 0.1.2

> [!TIP]
> ### ⬇️ Download
> **Windows:** [**Hyperbolic-0.1.2-windows-x64.zip**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.2/Hyperbolic-0.1.2-windows-x64.zip). Unzip it over your old folder (your ROMs, BIOS, saves and settings stay, with one exception for some folder names, see the known limits) or anywhere new, then run `Hyperbolic.exe`.
> **Linux and Steam Deck:** [**Hyperbolic-0.1.2-linux-x86_64.AppImage**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.2/Hyperbolic-0.1.2-linux-x86_64.AppImage).
> **Mac (Apple Silicon, macOS 15 or newer):** [**hyperbolic-0.1.2-macos-arm64.zip**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.2/hyperbolic-0.1.2-macos-arm64.zip). Open it and move `Hyperbolic.app` to Applications. It isn't notarized by Apple, so the first time choose *Open Anyway* in *System Settings → Privacy & Security* ([Mac guide](https://github.com/devall96/Hyperbolic/blob/main/docs/macos.md)).
> With **[RecompLauncher](https://recomplauncher.com)** or **[Quiver](https://quiverlauncher.com)**, update Hyperbolic there.

**A fix release: all three games had scenes where the program could close by itself, and the ones we know of are fixed. Also, "Compiling failed" while a game is being built is handled better, the mouse works properly in the in-game menu, and the menu and widescreen have the right size on Retina Macs.** Thank you to the players who reported them.

### 🔧 What's fixed
- **Scenes that wait for you no longer close the program.** Some scenes ran in a slow fallback mode that ended the program after a set amount of work, about half a minute of game time. If you pressed on quickly you got through; if you took your time, it could close. These are the scenes we know of, and they now run as normal game code:
  - **Buu's Fury:** the scenes of Goku against Majin Vegeta, after the first half of the fight.
  - **The Legacy of Goku II:** the message after picking up the Mathbook in Gohan's bedroom, if it was left open for about half a minute.
  - **The Legacy of Goku:** the picture of Goku on the Flying Nimbus, if it was left on screen for about half a minute.
- **The fallback mode no longer ends the program just because a scene is long,** so a scene of this kind that we missed shouldn't close it either. In our tests of the three scenes above, saving a state, loading it and closing the window also worked in this mode. Parts of all three games still use this mode and can stutter there, and a game can still stop for other reasons, so please report it if one does.
- **The build no longer gives up the first time the compiler is refused.** On one Windows PC the build stopped with *failed to spawn: AccessDenied* (code 25): Windows would not let the compiler in the `gamekit` folder start. Hyperbolic now waits a moment and tries the refused parts again, with fewer compilers at once and at last one at a time. If nothing gets through, it stops after about 15 seconds of waiting. A real compile error still stops the build straight away.
- **If the compiler stays blocked, Hyperbolic says so.** The message says that Windows or security software stopped a program, which one, and which folder to allow. RecompLauncher shows this as code 28; code 25 still means any other failed build.
- **Smart App Control is named when it is the reason.** Then Hyperbolic stops at once instead of trying again (see the known limits).
- **A folder Hyperbolic can't write to and a full disk get their own messages,** instead of a failed build.
- **The build no longer gets stuck on files dated in the future.** On Windows that could happen if the PC's clock was wrong, or, in some time zones, within hours of a release.
- **On Macs with a Retina screen, the in-game menu and widescreen fill the window.** The menu was drawn at a quarter of its size in the top left corner, with its left edge cut off, and with widescreen on the game filled only a quarter of the window. Both were already wrong in 0.1.1.
- **Mouse clicks in the in-game menu count.** In 0.1.1, with widescreen off, a click was lost if the mouse moved even a little while the button was down.
- **Clicks made during play no longer act in the menu.** With widescreen on, a click in the game could be carried out when you next opened the menu. If it was on the spot of *Load state* or *Save state*, that loaded the state or saved over it. Without widescreen it could happen too, in fewer cases. Holding the button on a row while Esc closed the menu could do the same.
- **The left arrow next to a menu setting goes back.** A click on it went forward.
- **On Macs, a click on *Fullscreen* in the menu gets you back to the window.** It got stuck in fullscreen.
- **The game picture keeps up when a click changes the window size.** After a click on *Window scale* in the menu, the game could stay at its old size and fill only part of the window. On Linux, leaving fullscreen by a click could leave only an enlarged corner. We saw this on Linux, on a Mac and on Windows.
- **On Windows, umlauts, accents and other scripts in the folder path no longer get in the way.** With a name like *Jürgen* or *José* in the path, a game closed as soon as it started. With Polish letters it looked for some of its files in a second folder with a similar name, and with Japanese characters it had no mods. With both, windows asking for the ROM could open by themselves. We saw this on a Windows 11 PC. The fix relies on something Windows has had since Windows 10 version 1903; on older Windows nothing changes.
- **Two copies of Hyperbolic no longer get in each other's way** while a game is being built: the second waits for the first. On Linux the same goes for starting the AppImage twice at once.
- **Closing the window while a game is being built stops the compiler too.** The next start builds the game from there.
- **`native/build.log` says more:** which part was refused, the system's error code, and each new try. If a build still fails, please send that file with your report.

**Each game builds itself again once** the first time you start it after this update. Your saves and settings stay, with one exception for some folder names on Windows (see the known limits).

### Known limits
- **Windows may warn about this download or block it,** because it isn't signed. If you see *Windows protected your PC*, choose *More info*, then *Run anyway*, if you trust this download.
- **Smart App Control (Windows 11) blocks Hyperbolic while it is on.** It refuses unsigned programs it doesn't know, and that includes the game Hyperbolic builds on your PC. On our test PC 0.1.1 didn't start at all with it on; a test build of this version opened, but couldn't build a game.
- **Steam Deck: not tested.** The AppImage is made to run there, but nobody has played Hyperbolic on one yet.
- **In the smallest window (scale 1) the in-game menu shows no settings,** only the tabs. Make the window bigger by dragging its corner, or press Esc, Down, Right: that raises the window scale even though you cannot see the row.
- **Windows, folders with Polish or similar letters in the path:** 0.1.1 may have made a second folder with a similar name (for example *Lukasz* next to *Łukasz*). Your settings, controls and added mods are in that one: copy its `.ini` files and its `mods` folder into the real one, replacing the files there. Your saves already are in the real one.
- **If Hyperbolic closes at start because it can't read a ROM or BIOS path it remembered,** delete `rom_log.cfg`, `rom_log2.cfg`, `rom_buu.cfg` or `bios.cfg` next to `Hyperbolic.exe` and choose the file again. We only know this from a file we damaged on purpose.
- **Coming straight from 0.1.0: controller buttons or directions you had cleared are set again once,** at the first start. Clear them again on Hyperbolic's settings page, under **Configure** for the controller (in RecompLauncher, turn on *Controls page before play* to get there); after that they stay cleared. If you have already used 0.1.1, this doesn't happen again.
- **On Linux with X11, choosing *Fullscreen* in the menu with a controller can leave the marking stuck on *Window scale*.** Use the mouse there: a click on *Fullscreen* goes back to the window. 0.1.1 does the same.
- The same as 0.1.1: apart from the scenes above, only the opening and the first areas of each game have been run, widescreen has open reports upstream, and a controller can need one click on the window before it responds.

> [!NOTE]
> **It's been tested, but if you run into any issues, please [report them](https://github.com/devall96/Hyperbolic/issues) and I'll look into it.**
>
> I'm very crunched for time right now with the holidays and dental work, but I'm still here maintaining all I can! The recomp scene changes and evolves so fast, and I'm just one person doing my best to keep up lol

> [!IMPORTANT]
> **Made with AI.** Written by Claude (Anthropic) through Claude Code, directed and tested by [devall96](https://github.com/devall96). Bring your own ROMs and BIOS: no game files, and no code or data from any game, are included. Not affiliated with the games' owners or publishers, or with Nintendo. Non-commercial use only (gbarecomp is PolyForm Noncommercial 1.0.0).
