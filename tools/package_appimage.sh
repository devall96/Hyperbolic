#!/usr/bin/env bash
# Build Hyperbolic's Linux AppImage (x86_64):
#
#   tools/package_appimage.sh <version>
#
# Needs a C/C++ toolchain, cmake, ninja, python3, the X11 / Wayland /
# PulseAudio / ALSA / udev development headers (for SDL's runtime-loaded
# backends) and appimagetool (in $APPIMAGETOOL, on PATH, or at
# tools/appimagetool-x86_64.AppImage). No ROM and no BIOS: the AppImage carries
# no code made from any game. Each player's ROMs and BIOS are recompiled and
# compiled into game modules on their machine with the game kit packed here
# (gbarecomp/docs/GAME_MODULES.md), so this runs anywhere, GitHub Actions included.
#
# The AppImage needs a glibc at least as new as the build machine's: releases are
# built by tools/release_appimage.sh in an AlmaLinux 8 container (glibc 2.28).
#
# Writes out/release/Hyperbolic-<version>-linux-x86_64.AppImage, SHA256SUMS-linux.txt
# and BUILDINFO-linux.json. Like package_release.ps1 it copies files in from a
# fixed list and never packages a ROM, a BIOS, a save, the player's settings,
# card art made from a ROM or code recompiled from a ROM or BIOS. The audit
# (tools/audit_package.py with tools/package_allowlist_linux.txt) fails the build
# if any of those, an unlisted file or a personal path gets in. With the ROMs and
# BIOS at hand (HYPERBOLIC_ROM_DIR holding "DBZ Buu", "DBZ LoG2", "DBZ LoG";
# HYPERBOLIC_BIOS), it also looks for their bytes.
set -euo pipefail

version="${1:?usage: tools/package_appimage.sh <version>}"
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
work="${APPIMAGE_WORK:-$root/build-appimage}"
sdl_src="$root/gbarecomp/platform/android/third_party/SDL"
sdl_prefix="$work/sdl"
name="Hyperbolic-$version-linux-x86_64"
out="$root/out/release"
appdir="$out/$name.AppDir"
payload="$appdir/usr/lib/hyperbolic"
jobs="$(nproc)"

appimagetool="${APPIMAGETOOL:-$(command -v appimagetool || true)}"
[[ -z "$appimagetool" && -x "$root/tools/appimagetool-x86_64.AppImage" ]] &&
    appimagetool="$root/tools/appimagetool-x86_64.AppImage"
[[ -n "$appimagetool" ]] || { echo "appimagetool not found (set APPIMAGETOOL)" >&2; exit 1; }

# Source paths mapped to "." so no local path ends up in a binary.
map="-ffile-prefix-map=$root=."

# ---- SDL2 from gbarecomp's pinned source ------------------------------------
# Built as a shared library whose video/audio backends (X11, Wayland, PulseAudio,
# PipeWire, ALSA, ...) are dlopen()ed from the player's system: it links only
# libc/libm, so the AppImage doesn't carry (or clash with) desktop libraries.
if [[ ! -f "$sdl_prefix/lib/libSDL2-2.0.so.0" ]]; then
    cmake -S "$sdl_src" -B "$work/sdl-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$sdl_prefix" -DCMAKE_INSTALL_LIBDIR=lib -DSDL_SHARED=ON -DSDL_STATIC=OFF \
        -DSDL_TEST=OFF -DSDL_RPATH=OFF -DCMAKE_C_FLAGS="$map"
    cmake --build "$work/sdl-build" -j "$jobs"
    cmake --install "$work/sdl-build"
fi

# ---- the compiler the game kit carries ------------------------------------------
zig_dir="${HYPERBOLIC_ZIG_DIR:-$root/tools/toolchain-cache/zig-linux}"
[[ -x "$zig_dir/zig" ]] || python3 "$root/tools/zig_toolchain.py" --platform linux --dest "$zig_dir"

# ---- Hyperbolic ----------------------------------------------------------------
# $ORIGIN/lib finds the bundled SDL next to the program; no build-tree RPATH.
cmake -S "$root" -B "$work/game" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$sdl_prefix" -DSDL2_DIR="$sdl_prefix/lib/cmake/SDL2" \
    -DOpenGL_GL_PREFERENCE=LEGACY \
    -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON -DCMAKE_INSTALL_RPATH='$ORIGIN/lib' \
    -DCMAKE_EXE_LINKER_FLAGS="${HYPERBOLIC_LDFLAGS:-}" \
    -DCMAKE_C_FLAGS="$map" -DCMAKE_CXX_FLAGS="$map" \
    -DHYPERBOLIC_ZIG_DIR="$zig_dir"
cmake --build "$work/game" --target Hyperbolic hyperbolic_gamekit -j "$jobs"
build="$work/game"

# ---- AppDir: a fixed list, like the Windows package ------------------------------
rm -rf "$appdir"
mkdir -p "$payload/lib" "$appdir/usr/share/applications" \
         "$appdir/usr/share/icons/hicolor/256x256/apps"

install -m755 "$build/Hyperbolic" "$payload/"
strip --strip-unneeded "$payload/Hyperbolic"
if [[ -f "$build/gbarecomp-hqx.so" ]]; then
    install -m755 "$build/gbarecomp-hqx.so" "$payload/"
    strip --strip-unneeded "$payload/gbarecomp-hqx.so"
    mkdir -p "$payload/third-party/hqx"
    cp "$build/third-party/hqx/"* "$payload/third-party/hqx/"
fi
cp -L "$sdl_prefix/lib/libSDL2-2.0.so.0" "$payload/lib/"
strip --strip-unneeded "$payload/lib/libSDL2-2.0.so.0"
# libGL.so.1 is on every desktop; GLVND's libOpenGL.so.0 often isn't.
if readelf -d "$payload/Hyperbolic" | grep -q 'libOpenGL.so'; then
    echo "Hyperbolic links libOpenGL.so.0; it must use libGL.so.1" >&2; exit 1
fi
if ! readelf -d "$payload/Hyperbolic" | grep -qE 'R(UN)?PATH.*\$ORIGIN/lib' ||
   ! ldd "$payload/Hyperbolic" | grep -q "libSDL2-2.0.so.0 => $payload/lib/"; then
    echo "Hyperbolic doesn't load the bundled SDL2 from \$ORIGIN/lib" >&2; exit 1
fi

# Fonts and Hyperbolic's own art, by name. Never assets/img/boxart_*: made from the player's ROMs.
mkdir -p "$payload/assets/fonts/licenses" "$payload/assets/img"
for f in LatoLatin-Bold.ttf LatoLatin-Regular.ttf NotoSansSymbols2-Regular.ttf OpenMoji-black-glyf.ttf \
         ui_body.ttf ui_bold.ttf ui_title.ttf licenses/Kanit-OFL.txt licenses/Bangers-OFL.txt; do
    cp "$build/assets/fonts/$f" "$payload/assets/fonts/$f"
done
for f in brand_game.tga verdict_bad.tga verdict_none.tga verdict_ok.tga verdict_warn.tga \
         flags.png icon.png icon.ico; do
    cp "$build/assets/img/$f" "$payload/assets/img/$f"
done
# The handheld on the Controls page is Hyperbolic's own drawing, from the source tree.
cp "$root/art/pad/pad_gba.tga" "$payload/assets/img/pad_gba.tga"
# Each game's config and licence, from the source tree.
for g in buu log log2; do
    mkdir -p "$payload/games/$g"
    find "$root/games/$g" -maxdepth 1 -type f -exec cp {} "$payload/games/$g/" \;
done
# Preloaded mod manifests, from the source tree (never the player's mods/state.toml).
(cd "$root/mods/preloaded" && find packages -name manifest.toml) | while read -r m; do
    mkdir -p "$payload/mods/$(dirname "$m")"
    cp "$root/mods/preloaded/$m" "$payload/mods/$m"
done
# The game kit: recompiler, module SDK and compiler. AppRun runs it from the image.
mkdir -p "$payload/gamekit/sdk"
for f in KIT_ID gba_bios.toml gba_recompile; do cp "$build/gamekit/$f" "$payload/gamekit/$f"; done
cp "$build/gamekit/sdk/"* "$payload/gamekit/sdk/"
strip --strip-unneeded "$payload/gamekit/gba_recompile"
cp -R "$build/gamekit/zig" "$payload/gamekit/zig"

# Folders for the player's files (in the data folder; AppRun copies the notes).
mkdir -p "$payload/roms" "$payload/bios"
printf "Copy your own .gba files here (any file names), or drop them on the Hyperbolic window.\nSupported: the USA releases listed in README.txt.\n" \
    > "$payload/roms/PUT YOUR ROMS HERE.txt"
printf "Required: your own Game Boy Advance BIOS dump as gba_bios.bin, or drop it on the Hyperbolic window.\nSHA-1: 300c20df6731a33952ded8c436f7f186d25d3492\n" \
    > "$payload/bios/PUT YOUR BIOS HERE.txt"

# Licences.
lic="$payload/licenses"
mkdir -p "$lic"
cp "$root/LICENSE" "$lic/Hyperbolic-MIT.txt"
cp "$root/THIRD_PARTY_NOTICES.md" "$payload/"
cp "$root/gbarecomp/LICENSE" "$lic/gbarecomp-PolyForm-Noncommercial-1.0.0.txt"
cp "$root/gbarecomp/PERMISSIONS.md" "$lic/gbarecomp-PERMISSIONS.md"
cp "$root/gbarecomp/THIRD_PARTY_ATTRIBUTION.md" "$lic/gbarecomp-THIRD-PARTY-ATTRIBUTION.md"
cp "$root/recomp-ui/LICENSE" "$lic/recomp-ui-MIT.txt"
cp "$sdl_src/LICENSE.txt" "$lic/SDL2-zlib.txt"
cp "$root/third_party/fonts/Kanit/OFL.txt" "$lic/Kanit-OFL-1.1.txt"
cp "$root/third_party/fonts/Bangers/OFL.txt" "$lic/Bangers-OFL-1.1.txt"
cp "$root/recomp-ui/assets/common/fonts/NOTICE.md" "$lic/Launcher-fonts-NOTICE.md"
cp "$root/recomp-ui/src/third_party/imgui/LICENSE.txt" "$lic/DearImGui-MIT.txt"
cp "$root/docs/README-release-linux.txt" "$payload/README.txt"
cp "$root/recomplauncher.json" "$payload/"
python3 -c 'import json,sys; json.load(open(sys.argv[1]))' "$payload/recomplauncher.json"

# Build stamp: AppRun refreshes the player's copy when this changes.
printf '%s-%s\n' "$version" "$(cat "$payload/Hyperbolic" "$payload/gamekit/KIT_ID" | sha256sum | cut -c1-16)" \
    > "$payload/.build-stamp"

# AppImage metadata.
install -m755 "$root/packaging/linux/AppRun" "$appdir/AppRun"
cp "$root/packaging/linux/hyperbolic.desktop" "$appdir/hyperbolic.desktop"
echo "X-AppImage-Version=$version" >> "$appdir/hyperbolic.desktop"
# RecompLauncher reads /recomplauncher.json inside the AppImage.
cp "$root/recomplauncher.json" "$appdir/recomplauncher.json"
cp "$root/packaging/linux/hyperbolic.desktop" "$appdir/usr/share/applications/"
cp "$root/art/icon/hyperbolic_256.png" "$appdir/hyperbolic.png"
cp "$root/art/icon/hyperbolic_256.png" "$appdir/usr/share/icons/hicolor/256x256/apps/hyperbolic.png"
ln -s hyperbolic.png "$appdir/.DirIcon"

# ---- audit ----------------------------------------------------------------------
# Every file on the allowlist; no ROM/BIOS files, saves, settings, game code
# (recompiler-made names; with the ROMs and BIOS at hand, slices of their bytes
# too) or personal strings. The build machine's home and user name come from the
# host for container builds.
audit_home="${AUDIT_HOME:-$HOME}"; audit_user="${AUDIT_USER:-${USER:-$(id -un)}}"
audit=(python3 "$root/tools/audit_package.py" "$appdir"
       --allowlist "$root/tools/package_allowlist_linux.txt"
       --trusted "$zig_dir=usr/lib/hyperbolic/gamekit/zig"
       --needle "Claude Work" --needle devall96@ --needle "/home/$audit_user/")
[[ ${#audit_home} -gt 1 ]] && audit+=(--needle "$audit_home/")
rom_dir="${HYPERBOLIC_ROM_DIR:-}"
roms=0
if [[ -n "$rom_dir" ]]; then
    for r in "DBZ Buu/Dragon Ball Z - Buu's Fury (USA).gba" \
             "DBZ LoG2/Dragon Ball Z - The Legacy of Goku II (USA).gba" \
             "DBZ LoG/Dragon Ball Z - The Legacy of Goku (USA).gba"; do
        [[ -f "$rom_dir/$r" ]] && { audit+=(--rom "$rom_dir/$r"); roms=$((roms + 1)); }
    done
fi
[[ -n "${HYPERBOLIC_BIOS:-}" && -f "${HYPERBOLIC_BIOS}" ]] && audit+=(--bios "$HYPERBOLIC_BIOS")
"${audit[@]}"

# Files dated in the future can lock up Zig 0.17.1 (src/game_build.cpp,
# use_past_dates): two days before the commit is in the past in every time zone.
python3 - "$appdir" "$(git -C "$root" log -1 --format=%ct)" <<'PY'
import os, sys
when = int(sys.argv[2]) - 2 * 86400
for folder, _, files in os.walk(sys.argv[1]):
    for name in files:
        os.utime(os.path.join(folder, name), (when, when), follow_symlinks=False)
PY

# ---- AppImage, sums, build info --------------------------------------------------
image="$out/$name.AppImage"
rm -f "$image"
ARCH=x86_64 APPIMAGE_EXTRACT_AND_RUN=1 "$appimagetool" --no-appstream "$appdir" "$image"

commit() { git -C "$1" rev-parse HEAD; }
glibc="$(objdump -T "$payload/Hyperbolic" "$payload/lib/libSDL2-2.0.so.0" "$payload/gamekit/gba_recompile" |
         grep -oE 'GLIBC_[0-9.]+' | sort -Vu | tail -1)"
cat > "$out/BUILDINFO-linux.json" <<JSON
{
  "name": "Hyperbolic",
  "version": "$version",
  "platform": "linux-x86_64",
  "built_utc": "$(date -u +%Y-%m-%dT%H:%M:%SZ)",
  "hyperbolic_commit": "$(commit "$root")",
  "gbarecomp_commit": "$(commit "$root/gbarecomp")",
  "recomp_ui_commit": "$(commit "$root/recomp-ui")",
  "rom_sha1": {
    "log": "a3c8c76742f11fc6a3f6e3fcca20992458cac0b5",
    "log2": "18e0715dec419f3501c301511530d2edcd590f8b",
    "buu": "f1c4b07554d2a3b1ad2f325307051e775ce68087"
  },
  "min_glibc": "${glibc#GLIBC_}",
  "toolchain": "$(${CXX:-c++} --version | head -1), CMake Release",
  "game_kit": "$(cat "$payload/gamekit/KIT_ID")",
  "game_compiler": "$(cat "$payload/gamekit/zig/VERSION")",
  "audited_against_roms": $([[ $roms -eq 3 && -n "${HYPERBOLIC_BIOS:-}" ]] && echo true || echo false)
}
JSON
(cd "$out" && sha256sum "$name.AppImage" BUILDINFO-linux.json > SHA256SUMS-linux.txt)
ls -la "$image"
echo "needs glibc >= ${glibc#GLIBC_}"
