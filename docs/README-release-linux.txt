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

Your own Game Boy Advance BIOS dump (gba_bios.bin), required: all three games run on it.

  Game Boy Advance BIOS                         SHA-1 300c20df6731a33952ded8c436f7f186d25d3492

A 64-bit Linux with glibc 2.28 or newer (Ubuntu 20.04, Debian 10, Fedora 29, any SteamOS 3 and later)
and OpenGL.

Getting started
---------------
1. Make the AppImage executable (chmod +x Hyperbolic-*.AppImage, or Properties > Permissions in your
   file manager) and run it.
2. Drop your BIOS and your .gba files on the Hyperbolic window, or put the BIOS in
   ~/.local/share/Hyperbolic/bios/gba_bios.bin and the ROMs in ~/.local/share/Hyperbolic/roms.
   Hyperbolic works out which file is which.
3. Choose a game and press Enter.

On a Steam Deck, add the AppImage to Steam (Add a Non-Steam Game) to play it in Game Mode.

The first start of each game builds it from your ROM, and the first of all also builds the BIOS (a
minute or two, once). The AppImage holds no code, art or sound from any game or from the BIOS: its
game kit (Hyperbolic's recompiler and the Zig compiler) makes each game on your machine, into
~/.local/share/Hyperbolic/native. The pictures on the game cards are made from your ROMs too.

Hyperbolic runs from ~/.local/share/Hyperbolic (or $HYPERBOLIC_HOME if you set it): the AppImage
copies the program there on first start and after an update. For a portable setup, put an empty
portable.txt next to the AppImage: everything then lives in Hyperbolic-data beside it.

In the picker: Left/Right choose, Enter plays, Tab opens that game's settings, controls and mods.
In a game: Esc (or a stick click, or Select + Start on a controller) opens the menu: display,
resolution, graphics filters, enhanced audio, save states, rewind, and Back to Hyperbolic.

Your saves are in ~/.local/share/Hyperbolic/saves, one folder per game. Your settings are in
config.ini, keybinds.ini and hyperbolic.ini in the same folder, shared by the three games. Delete
that folder to start over.

Help, updates and the source: https://github.com/devall96/Hyperbolic
Licences: the licenses folder and THIRD_PARTY_NOTICES.md. The program as a whole may only be used and
shared for non-commercial purposes (gbarecomp is PolyForm Noncommercial 1.0.0).
