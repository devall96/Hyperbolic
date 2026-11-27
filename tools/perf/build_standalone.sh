#!/usr/bin/env bash
# Builds mstan's three standalone ports from source, for frame-time comparison
# with Hyperbolic (tools/perf/run_suite.ps1 -Standalone). Run from Git Bash.
#
#   tools/perf/build_standalone.sh <clones dir> <roms dir> <bios file> [game ...]
#
# <clones dir> holds buu/, log2/ and log/: clones of mstan's
# DragonBallZBuusFuryRecomp, DragonBallZLegacyofGokuIIRecomp and
# DragonBallZLegacyOfGokuRecomp with their submodules. Keep it on a short path
# (the nested submodules run past Windows' path limit otherwise) and outside
# git: the build output there is made from the ROMs and the BIOS. <roms dir>
# holds "DBZ Buu", "DBZ LoG2" and "DBZ LoG" with the USA ROMs. Nothing is copied:
# the ROM and BIOS are read where they are.
set -u
UP="$1"; ROMS="$2"; BIOS="$3"; shift 3
GAMES=("$@"); [ ${#GAMES[@]} -eq 0 ] && GAMES=(buu log2 log)
export PATH="/c/msys64/mingw64/bin:$PATH"

rom_of() {
  case "$1" in
    buu)  echo "$ROMS/DBZ Buu/Dragon Ball Z - Buu's Fury (USA).gba" ;;
    log2) echo "$ROMS/DBZ LoG2/Dragon Ball Z - The Legacy of Goku II (USA).gba" ;;
    log)  echo "$ROMS/DBZ LoG/Dragon Ball Z - The Legacy of Goku (USA).gba" ;;
  esac
}
target_of() {
  case "$1" in
    buu)  echo DragonBallZBuusFuryRecomp ;;
    log2) echo DragonBallZLegacyofGokuIIRecomp ;;
    log)  echo DragonBallZLegacyOfGokuRecomp ;;
  esac
}

for g in "${GAMES[@]}"; do
  d="$UP/$g"; rom="$(cygpath -w "$(rom_of "$g")")"; target="$(target_of "$g")"
  echo "=== $g: recompiler"
  cmake -S "$d/gbarecomp" -B "$d/gbarecomp/build" -G Ninja -DCMAKE_BUILD_TYPE=Release > "$d/build_tool.log" 2>&1 &&
    cmake --build "$d/gbarecomp/build" --target gba_recompile >> "$d/build_tool.log" 2>&1 || { echo "$g: recompiler build failed (see $d/build_tool.log)"; continue; }
  echo "=== $g: generate from the ROM"
  "$d/gbarecomp/build/gba_recompile.exe" --rom "$rom" --config "$d/game.toml" --out "$d/generated" --max-functions 65536 > "$d/regen.log" 2>&1 || { echo "$g: regen failed (see $d/regen.log)"; continue; }
  if grep -q '^hle = false' "$d/game.toml"; then
    echo "=== $g: generate the BIOS (the port's config runs the recompiled BIOS)"
    "$d/gbarecomp/build/gba_recompile.exe" --bios "$(cygpath -w "$BIOS")" --config "$d/gbarecomp/bios/gba_bios.toml" --out "$d/gbarecomp/src/runtime/generated_bios" > "$d/regen_bios.log" 2>&1 || { echo "$g: BIOS regen failed (see $d/regen_bios.log)"; continue; }
  fi
  echo "=== $g: build"
  cmake -S "$d" -B "$d/build" -G Ninja -DCMAKE_BUILD_TYPE=Release > "$d/build_game.log" 2>&1 &&
    cmake --build "$d/build" --target "$target" >> "$d/build_game.log" 2>&1 || { echo "$g: game build failed (see $d/build_game.log)"; tail -20 "$d/build_game.log"; continue; }
  ls -la "$d/build/$target.exe"
done
