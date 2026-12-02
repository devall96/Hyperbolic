Hyperbolic
==========

One launcher for three Game Boy Advance action RPGs, each built on your Mac as a static recompilation
with gbarecomp. A fan project, made with AI (Claude). Not affiliated with the games' owners or
publishers, or with Nintendo.

Hyperbolic stands on Matthew Stanley's work: gbarecomp, recomp-ui, and his ports of all three games,
which each game here starts from. See THIRD_PARTY_NOTICES.md.

This is the Mac build: Apple Silicon (M1 or newer), macOS 15 or newer.

What you need (not included, never will be)
-------------------------------------------
Your own ROM of each game you want to play (USA releases):

  Dragon Ball Z - The Legacy of Goku (USA)      SHA-1 a3c8c76742f11fc6a3f6e3fcca20992458cac0b5
  Dragon Ball Z - The Legacy of Goku II (USA)   SHA-1 18e0715dec419f3501c301511530d2edcd590f8b
  Dragon Ball Z - Buu's Fury (USA)              SHA-1 f1c4b07554d2a3b1ad2f325307051e775ce68087

Your own Game Boy Advance BIOS dump (gba_bios.bin), required: all three games run on it.

  Game Boy Advance BIOS                         SHA-1 300c20df6731a33952ded8c436f7f186d25d3492

Getting started
---------------
1. Move Hyperbolic.app to Applications (or anywhere you like) and open it.
2. The first time, macOS says it can't check Hyperbolic for malicious software, because the app is not
   notarized by Apple. Open System Settings > Privacy & Security, scroll down to the message about
   Hyperbolic and choose Open Anyway. You only do this once per version.
3. Drop your BIOS and your .gba files on the Hyperbolic window. Hyperbolic works out which file is
   which. (Or put them in ~/Library/Application Support/Hyperbolic: the BIOS in bios as gba_bios.bin,
   the ROMs in roms.)
4. Choose a game and press Enter.

The first start of each game builds it from your ROM, and the first of all also builds the BIOS (well
under a minute on an M-series Mac, once). The app holds no code, art or sound from any game or from the
BIOS: its game kit (Hyperbolic's recompiler and the Zig compiler, inside the app) makes each game on your
Mac, into ~/Library/Application Support/Hyperbolic/native. You don't need Xcode. The pictures on the
game cards are made from your ROMs too.

In the picker: Left/Right choose, Enter plays, Tab opens that game's settings, controls and mods.
In a game: Esc (or a stick click, or Select + Start on a controller) opens the menu: display,
graphics filters, enhanced audio, save states, rewind, and Back to Hyperbolic.

Hyperbolic keeps everything it writes in ~/Library/Application Support/Hyperbolic (or $HYPERBOLIC_HOME
if you set it); the app itself never changes. For a portable setup, put an empty portable.txt next to
Hyperbolic.app: everything then lives in Hyperbolic-data beside it. Started from RecompLauncher, it
uses the folder RecompLauncher gives it.

Your saves are in the saves folder there, one folder per game. Your settings are in config.ini,
keybinds.ini and hyperbolic.ini in the same folder, shared by the three games. Delete that folder to
start over. (In Finder: Go > Go to Folder, then type ~/Library/Application Support/Hyperbolic.)

If a game build stops with an error, send ~/Library/Application Support/Hyperbolic/native/build.log
with a bug report; logs/hyperbolic.log helps with any other problem.

Help, updates and the source: https://github.com/devall96/Hyperbolic
Licences: Hyperbolic.app/Contents/Resources/licenses and THIRD_PARTY_NOTICES.md there. The program as
a whole may only be used and shared for non-commercial purposes (gbarecomp is PolyForm
Noncommercial 1.0.0).
