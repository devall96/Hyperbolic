Hyperbolic
==========

One launcher for three Game Boy Advance action RPGs, each built on your PC as a static recompilation
with gbarecomp. A fan project, made with AI (Claude). Not affiliated with the games' owners or
publishers, or with Nintendo.

Hyperbolic stands on Matthew Stanley's work: gbarecomp, recomp-ui, and his ports of all three games,
which each game here starts from. See THIRD_PARTY_NOTICES.md.

What you need (not included, never will be)
-------------------------------------------
Your own ROM of each game you want to play (USA releases):

  Dragon Ball Z - The Legacy of Goku (USA)      SHA-1 a3c8c76742f11fc6a3f6e3fcca20992458cac0b5
  Dragon Ball Z - The Legacy of Goku II (USA)   SHA-1 18e0715dec419f3501c301511530d2edcd590f8b
  Dragon Ball Z - Buu's Fury (USA)              SHA-1 f1c4b07554d2a3b1ad2f325307051e775ce68087

A Game Boy Advance BIOS is optional (SHA-1 300c20df6731a33952ded8c436f7f186d25d3492). With one in
bios\gba_bios.bin the two Legacy of Goku games run on it; without one they run on built-in
replacements. Buu's Fury does not use it.

Getting started
---------------
1. Unzip this folder anywhere you can write to (not Program Files).
2. Run Hyperbolic.exe. Drop your .gba files on the window, or put them in the roms folder.
   Hyperbolic works out which game each one is.
3. Choose a game and press Enter.

The first start of each game builds it from your ROM (a minute or two, once). This download holds no
code, art or sound from any game: the game kit in the gamekit folder (Hyperbolic's recompiler and the
Zig compiler) makes each game on your PC, into the native folder. The pictures on the game cards are
made from your ROMs too.

In the picker: Left/Right choose, Enter plays, Tab opens that game's settings, controls and mods.
In a game: Esc (or a stick click, or Select + Start on a controller) opens the menu: display,
resolution, graphics filters, enhanced audio, save states, rewind, and Back to Hyperbolic.

Your saves are in the saves folder, one folder per game. Your settings are in config.ini,
keybinds.ini and hyperbolic.ini next to Hyperbolic.exe, shared by the three games.

Licences: the licenses folder and THIRD_PARTY_NOTICES.md. The program as a whole may only be used and
shared for non-commercial purposes (gbarecomp is PolyForm Noncommercial 1.0.0).
