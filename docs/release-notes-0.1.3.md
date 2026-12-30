## Hyperbolic 0.1.3

> [!TIP]
> ### ⬇️ Download
> **Windows:** [**Hyperbolic-0.1.3-windows-x64.zip**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.3/Hyperbolic-0.1.3-windows-x64.zip). Unzip it over your old folder (your ROMs, BIOS, saves and settings stay, with one exception for some folder names, see the known limits) or anywhere new, then run `Hyperbolic.exe`.
> **Linux and Steam Deck:** [**Hyperbolic-0.1.3-linux-x86_64.AppImage**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.3/Hyperbolic-0.1.3-linux-x86_64.AppImage).
> **Mac (Apple Silicon, macOS 15 or newer):** [**hyperbolic-0.1.3-macos-arm64.zip**](https://github.com/devall96/Hyperbolic/releases/download/v0.1.3/hyperbolic-0.1.3-macos-arm64.zip). Open it and move `Hyperbolic.app` to Applications. It isn't notarized by Apple, so the first time choose *Open Anyway* in *System Settings → Privacy & Security* ([Mac guide](https://github.com/devall96/Hyperbolic/blob/main/docs/macos.md)).
> With **[RecompLauncher](https://recomplauncher.com)** or **[Quiver](https://quiverlauncher.com)**, update Hyperbolic there.

**Real widescreen in all three games, VSync, and a stick that walks straight.** Widescreen stays off until you turn it on under *Display*.

### ✨ What's new
- **Widescreen shows more of the world.** Maps, the flying scenes, weather, airships and submarines now fill the whole picture, and the health bar sits in the corner of the screen. Before, large parts were missing, repeated or in the wrong place.
- **Places narrower than the picture get side bars,** blurred or black, as you set them. The same goes for menus and title screens. The games have nothing to show there, and nothing is stretched.
- **VSync is on by default,** with a switch under *Display*. Before, it was always off, so the picture could tear. It turns itself off during fast-forward.

### 🔧 What's fixed
- **A controller stick walks straight.** A stick held slightly off made your character step diagonally now and then.
- **A controller that stops answering no longer keeps its last button pressed.** Until now that lasted until the controller came back, and a conversation could stand still even when you used the keyboard. Now the button is let go after a good half second, and the keyboard keeps working.
- **The in-game menu no longer jumps back to a resting mouse.** With the pointer lying on the menu, a controller or the arrow keys couldn't get away from that row.
- **Cheats switched on for one game no longer keep the other two from starting.**
- **The text on the launcher's first screen grows with its window,** so it stays readable on a large screen. On Linux desktops with scaling (X11), that screen, the build window and the game no longer open far too small. If you had raised the window scale to make up for it, lower it again.
- **Settings from the in-game menu stay when you use a game's settings page.** Until now, a few of them, such as the blurred side bars, went back to their defaults.
- **Controller buttons you cleared stay cleared** when you update straight from 0.1.0. If 0.1.1 or 0.1.2 already brought them back, clear them once more.
- **Linux and Mac: updating keeps mods you added yourself.** Until now, every update emptied the folder with the mod packages. **This update can only protect them from now on:** it replaces just the packages that come with Hyperbolic.
- **The Legacy of Goku II and Buu's Fury: the picture and the console's timing signals are handled in the console's order.** This also applies with widescreen off. In our comparison the picture is the same as in 0.1.2.

**Each game builds itself again once** the first time you start it after this update. Your saves and settings stay, with one exception for some folder names on Windows (see the known limits).

### Known limits
- **Widescreen is still experimental.** A person has played several areas of all three games with it, a few hours in all, and many recorded places were compared with the original picture, but no game has been played to the end. If something looks wrong at the sides, please report where you were.
- **Widescreen needs a little more work per frame.** Our test machines hold full speed.
- **Windows may warn about this download or block it,** because it isn't signed. If you see *Windows protected your PC*, choose *More info*, then *Run anyway*, if you trust this download.
- **Smart App Control (Windows 11) blocks Hyperbolic while it is on.** It refuses unsigned programs it doesn't know, and that includes the game Hyperbolic builds on your PC. On our test PC 0.1.1 didn't start at all with it on; a test build of this version opened, but couldn't build a game.
- **Steam Deck: not tested.** The AppImage is made to run there, but nobody has played Hyperbolic on one yet.
- **In the smallest window (scale 1) the in-game menu shows no settings,** only the tabs. Make the window bigger by dragging its corner, or press Esc, Down, Right: that raises the window scale even though you cannot see the row.
- **Windows, folders with Polish or similar letters in the path:** 0.1.1 may have made a second folder with a similar name (for example *Lukasz* next to *Łukasz*). Your settings, controls and added mods are in that one: copy its `.ini` files and its `mods` folder into the real one, replacing the files there. Your saves already are in the real one.
- **If Hyperbolic closes at start because it can't read a ROM or BIOS path it remembered,** delete `rom_log.cfg`, `rom_log2.cfg`, `rom_buu.cfg` or `bios.cfg` next to `Hyperbolic.exe` and choose the file again. We only know this from a file we damaged on purpose.
- **On Linux with X11, choosing *Fullscreen* in the menu with a controller can leave the marking stuck on *Window scale*.** Use the mouse there: a click on *Fullscreen* goes back to the window. 0.1.1 does the same.
- **Soft locks at Kid Buu in Buu's Fury:** a player reported them, and we couldn't recreate them. The controller fix in this version may help, but we don't know. If it still happens, please tell us where you were and which controller you use.
- **On some laptops F5 changes the brightness.** Hold Fn as well: Fn+Shift+F5 saves and Fn+F5 loads.
- A controller can need one click on the window before it responds.

> [!NOTE]
> **It's been tested, but if you run into any issues, please [report them](https://github.com/devall96/Hyperbolic/issues) and I'll look into it.**

> [!IMPORTANT]
> **Made with AI.** Written by Claude (Anthropic) through Claude Code, directed and tested by [devall96](https://github.com/devall96). Bring your own ROMs and BIOS: no game files, and no code or data from any game, are included. Not affiliated with the games' owners or publishers, or with Nintendo. Non-commercial use only (gbarecomp is PolyForm Noncommercial 1.0.0).
