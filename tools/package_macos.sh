#!/usr/bin/env bash
# Build Hyperbolic's macOS release (Apple Silicon, macOS 15+):
#
#   tools/package_macos.sh <version> [--rom-dir <dir>] [--bios <gba_bios.bin>] [--no-rom-audit]
#
# Needs Xcode's command-line tools, cmake, ninja and python3 with numpy (for the
# audit's ROM-byte check). Nothing from Homebrew ends up in the app. No ROM is
# needed to build: the app carries no code made from any game. The player's
# ROMs and BIOS are recompiled and compiled into game modules on their Mac with
# the game kit packed here (gbarecomp/docs/GAME_MODULES.md).
#
# Writes out/release/hyperbolic-<version>-macos-arm64.zip (Hyperbolic.app at the
# top, recomplauncher.json beside it), SHA256SUMS-macos.txt and
# BUILDINFO-macos.json. Like package_release.ps1 it copies a fixed list of
# files, never a ROM, BIOS, save, the player's settings, box art made from a
# ROM or code recompiled from one, and tools/audit_package.py fails the build on
# anything outside tools/package_allowlist_macos.txt, on a personal path, or (with
# --rom-dir/--bios) on any slice of the ROMs' or BIOS's bytes.
#
# The app is ad-hoc signed: players approve it once in System Settings >
# Privacy & Security. A public release can be re-signed with a Developer ID and
# notarized (it then needs com.apple.security.cs.disable-library-validation to
# load the game modules it builds).
set -euo pipefail

version="${1:?usage: tools/package_macos.sh <version> [--rom-dir <dir>] [--bios <file>] [--no-rom-audit]}"
shift
rom_dir=""
bios=""
no_rom_audit=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        --rom-dir) rom_dir="$2"; shift 2 ;;
        --bios) bios="$2"; shift 2 ;;
        --no-rom-audit) no_rom_audit=1; shift ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
work="${MACOS_WORK:-$root/build-macos}"
sdl_src="$root/gbarecomp/platform/android/third_party/SDL"
sdl_prefix="$work/sdl"
name="hyperbolic-$version-macos-arm64"
out="$root/out/release"
stage="$out/$name"
app="$stage/Hyperbolic.app"
contents="$app/Contents"
res="$contents/Resources"
# The official Zig build the game kit carries needs macOS 15.
min_macos=15.0
jobs="$(sysctl -n hw.ncpu)"
# A python3 with numpy (Homebrew's numpy is built for its newest pythons), else python3.
python="${PYTHON:-}"
if [[ -z "$python" ]]; then
    for p in python3.15 python3.14 python3.13 python3.12 python3; do
        if command -v "$p" >/dev/null && "$p" -c 'import numpy' 2>/dev/null; then python="$p"; break; fi
    done
    python="${python:-python3}"
fi

[[ "$(uname -s)" == Darwin && "$(uname -m)" == arm64 ]] ||
    { echo "build on an Apple Silicon Mac" >&2; exit 1; }

# The ROMs and BIOS the audit looks for, by their No-Intro names, anywhere
# under --rom-dir.
roms=()
if [[ -n "$rom_dir" ]]; then
    for r in "Dragon Ball Z - The Legacy of Goku (USA).gba" "Dragon Ball Z - The Legacy of Goku II (USA).gba" \
             "Dragon Ball Z - Buu's Fury (USA).gba"; do
        f="$(find "$rom_dir" -name "$r" -type f 2>/dev/null | head -1)"
        [[ -n "$f" ]] && roms+=("$f")
    done
fi
if [[ $no_rom_audit -eq 0 ]]; then
    [[ ${#roms[@]} -eq 3 && -f "$bios" ]] || {
        echo "the three ROMs (--rom-dir) and the BIOS (--bios) were not all found: the audit cannot" >&2
        echo "look for their bytes. Pass --no-rom-audit to package anyway." >&2
        exit 1
    }
    "$python" -c 'import numpy' 2>/dev/null ||
        { echo "the audit's ROM check needs numpy for $python (or pass --no-rom-audit)" >&2; exit 1; }
fi

# Source paths mapped to "." so no local path ends up in a binary. Through
# add_compile_options, which quotes it: the checkout path may have spaces.
mkdir -p "$work"
prefix_map="$work/prefix-map.cmake"
printf 'add_compile_options("-ffile-prefix-map=%s=.")\n' "$root" > "$prefix_map"
common=(-G Ninja -DCMAKE_PROJECT_INCLUDE="$prefix_map" -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64
        -DCMAKE_OSX_DEPLOYMENT_TARGET="$min_macos"
        # Homebrew's SDL (built for the newest macOS) must not be picked up.
        -DCMAKE_IGNORE_PREFIX_PATH=/opt/homebrew -DCMAKE_FIND_FRAMEWORK=LAST)

# ---- SDL2 from gbarecomp's pinned source ------------------------------------
# One dylib the app loads from Contents/Frameworks.
if [[ ! -f "$sdl_prefix/lib/libSDL2-2.0.0.dylib" ]]; then
    cmake -S "$sdl_src" -B "$work/sdl-build" "${common[@]}" \
        -DCMAKE_INSTALL_PREFIX="$sdl_prefix" -DCMAKE_INSTALL_LIBDIR=lib \
        -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST=OFF -DSDL_RPATH=OFF \
        -DCMAKE_INSTALL_NAME_DIR=@rpath
    cmake --build "$work/sdl-build" -j "$jobs"
    cmake --install "$work/sdl-build"
fi

# ---- the compiler the game kit carries ------------------------------------------
zig_dir="${HYPERBOLIC_ZIG_DIR:-$root/tools/toolchain-cache/zig-macos}"
[[ -x "$zig_dir/zig" ]] || "$python" "$root/tools/zig_toolchain.py" --platform macos --dest "$zig_dir"

# ---- Hyperbolic ----------------------------------------------------------------
cmake -S "$root" -B "$work/game" "${common[@]}" \
    -DCMAKE_PREFIX_PATH="$sdl_prefix" -DSDL2_DIR="$sdl_prefix/lib/cmake/SDL2" \
    -DSDL2_INCLUDE_DIR="$sdl_prefix/include/SDL2" -DSDL2_LIBRARY="$sdl_prefix/lib/libSDL2-2.0.0.dylib" \
    -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON -DCMAKE_INSTALL_RPATH='@executable_path/../Frameworks' \
    -DGBARECOMP_EMBED_SRC_DIR=OFF -DHYPERBOLIC_ZIG_DIR="$zig_dir"
cmake --build "$work/game" --target Hyperbolic hyperbolic_gamekit -j "$jobs"
build="$work/game"

# Everything the app links must be in the system or in the bundle.
check_links() {
    local bad
    bad="$(otool -L "$1" | tail -n +2 | awk '{print $1}' |
           grep -vE '^(/usr/lib/|/System/Library/|@rpath/libSDL2-2.0.0.dylib$|@rpath/'"$(basename "$1")"'$)' || true)"
    [[ -z "$bad" ]] || { echo "$1 links outside the system/bundle:" >&2; echo "$bad" >&2; exit 1; }
}
copy_one() {   # <from> <to inside Resources>
    mkdir -p "$(dirname "$res/$2")"
    cp "$1" "$res/$2"
}

# ---- Hyperbolic.app ----------------------------------------------------------------
rm -rf "$stage"
mkdir -p "$contents/MacOS" "$contents/Frameworks" "$res"

install -m755 "$build/Hyperbolic" "$contents/MacOS/Hyperbolic"
strip -x "$contents/MacOS/Hyperbolic"
cp "$sdl_prefix/lib/libSDL2-2.0.0.dylib" "$contents/Frameworks/"
check_links "$contents/MacOS/Hyperbolic"
# Graphics > Upscaling: the hqx library (LGPL-2.1+), a separate replaceable dylib
# loaded from SDL_GetBasePath() (Contents/Resources), with its source.
install -m755 "$build/gbarecomp-hqx.dylib" "$res/gbarecomp-hqx.dylib"
check_links "$res/gbarecomp-hqx.dylib"
for f in "$build"/third-party/hqx/*; do copy_one "$f" "third-party/hqx/$(basename "$f")"; done

# Fonts and Hyperbolic's own art, by name. Never assets/img/boxart_*: made from the player's ROMs.
for f in LatoLatin-Bold.ttf LatoLatin-Regular.ttf NotoSansSymbols2-Regular.ttf OpenMoji-black-glyf.ttf \
         ui_body.ttf ui_bold.ttf ui_title.ttf licenses/Kanit-OFL.txt licenses/Bangers-OFL.txt; do
    copy_one "$build/assets/fonts/$f" "assets/fonts/$f"
done
for f in brand_game.tga verdict_bad.tga verdict_none.tga verdict_ok.tga verdict_warn.tga flags.png icon.png; do
    copy_one "$build/assets/img/$f" "assets/img/$f"
done
# The handheld on the Controls page is Hyperbolic's own drawing, from the source tree.
copy_one "$root/art/pad/pad_gba.tga" "assets/img/pad_gba.tga"
# Each game's config and licence, from the source tree (not from the build, where a run may leave files).
for g in buu log log2; do
    for f in "$root/games/$g"/*; do [[ -f "$f" ]] && copy_one "$f" "games/$g/$(basename "$f")"; done
done
# Preloaded mod manifests, from the source tree (never the player's mods/state.toml).
(cd "$root/mods/preloaded/packages" && find . -name manifest.toml -type f) | while read -r m; do
    copy_one "$root/mods/preloaded/packages/${m#./}" "mods/packages/${m#./}"
done
# The game kit: recompiler, module SDK and compiler, run from the bundle
# (src/macos_bundle.cpp points HYPERBOLIC_KIT_DIR here).
for f in KIT_ID gba_bios.toml gba_recompile; do copy_one "$build/gamekit/$f" "gamekit/$f"; done
for f in "$build"/gamekit/sdk/*; do copy_one "$f" "gamekit/sdk/$(basename "$f")"; done
cp -R "$build/gamekit/zig" "$res/gamekit/zig"
strip -x "$res/gamekit/gba_recompile"
check_links "$res/gamekit/gba_recompile"

# Folders for the player's files.
mkdir -p "$res/roms" "$res/bios"
printf "Copy your own .gba files here (any file names), or drop them on the Hyperbolic window.\nSupported: the USA releases listed in README.txt.\n" \
    > "$res/roms/PUT YOUR ROMS HERE.txt"
printf "Required: your own Game Boy Advance BIOS dump as gba_bios.bin, or drop it on the Hyperbolic window.\nSHA-1: 300c20df6731a33952ded8c436f7f186d25d3492\n" \
    > "$res/bios/PUT YOUR BIOS HERE.txt"

# Licences.
copy_one "$root/LICENSE" licenses/Hyperbolic-MIT.txt
copy_one "$root/THIRD_PARTY_NOTICES.md" THIRD_PARTY_NOTICES.md
copy_one "$root/gbarecomp/LICENSE" licenses/gbarecomp-PolyForm-Noncommercial-1.0.0.txt
copy_one "$root/gbarecomp/PERMISSIONS.md" licenses/gbarecomp-PERMISSIONS.md
copy_one "$root/gbarecomp/THIRD_PARTY_ATTRIBUTION.md" licenses/gbarecomp-THIRD-PARTY-ATTRIBUTION.md
copy_one "$root/recomp-ui/LICENSE" licenses/recomp-ui-MIT.txt
copy_one "$sdl_src/LICENSE.txt" licenses/SDL2-zlib.txt
copy_one "$root/third_party/fonts/Kanit/OFL.txt" licenses/Kanit-OFL-1.1.txt
copy_one "$root/third_party/fonts/Bangers/OFL.txt" licenses/Bangers-OFL-1.1.txt
copy_one "$root/recomp-ui/assets/common/fonts/NOTICE.md" licenses/Launcher-fonts-NOTICE.md
copy_one "$root/recomp-ui/src/third_party/imgui/LICENSE.txt" licenses/DearImGui-MIT.txt
copy_one "$root/docs/README-release-macos.txt" README.txt
copy_one "$root/recomplauncher.json" recomplauncher.json
"$python" -c 'import json,sys; json.load(open(sys.argv[1]))' "$res/recomplauncher.json"

# Icon.
iconset="$work/Hyperbolic.iconset"
rm -rf "$iconset"; mkdir -p "$iconset"
for s in 16 32 128 256 512; do
    sips -z $s $s "$root/art/icon/hyperbolic_1024.png" --out "$iconset/icon_${s}x${s}.png" >/dev/null
    sips -z $((s*2)) $((s*2)) "$root/art/icon/hyperbolic_1024.png" --out "$iconset/icon_${s}x${s}@2x.png" >/dev/null
done
iconutil -c icns "$iconset" -o "$res/Hyperbolic.icns"

cat > "$contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>CFBundleName</key><string>Hyperbolic</string>
    <key>CFBundleDisplayName</key><string>Hyperbolic</string>
    <key>CFBundleIdentifier</key><string>io.github.devall96.hyperbolic</string>
    <key>CFBundleExecutable</key><string>Hyperbolic</string>
    <key>CFBundleIconFile</key><string>Hyperbolic</string>
    <key>CFBundlePackageType</key><string>APPL</string>
    <key>CFBundleShortVersionString</key><string>$version</string>
    <key>CFBundleVersion</key><string>$version</string>
    <key>CFBundleInfoDictionaryVersion</key><string>6.0</string>
    <key>LSMinimumSystemVersion</key><string>$min_macos</string>
    <key>LSApplicationCategoryType</key><string>public.app-category.role-playing-games</string>
    <key>NSHighResolutionCapable</key><true/>
    <key>GCSupportsControllerUserInteraction</key><true/>
    <key>NSHumanReadableCopyright</key><string>Fan-made port. Not affiliated with the games' owners or publishers, or with Nintendo.</string>
</dict>
</plist>
PLIST
plutil -lint "$contents/Info.plist" >/dev/null

# Build stamp: src/macos_bundle.cpp refreshes the player's data folder when it changes.
printf '%s-%s\n' "$version" "$(shasum -a 256 "$contents/MacOS/Hyperbolic" | cut -c1-16)" > "$res/.build-stamp"

# RecompLauncher wants the .app at the top of the zip with recomplauncher.json beside it.
cp "$root/recomplauncher.json" "$stage/"

# ---- audit ----------------------------------------------------------------------
# Before signing: the Zig tree must still match the pristine copy byte for byte.
audit=("$python" "$root/tools/audit_package.py" "$stage"
       --allowlist "$root/tools/package_allowlist_macos.txt"
       --trusted "$zig_dir=Hyperbolic.app/Contents/Resources/gamekit/zig"
       --needle "Claude Work" --needle "Claude Stuff" --needle devall96@
       --needle "/Users/${USER:-$(id -un)}/" --needle "$HOME/")
for r in ${roms[@]+"${roms[@]}"}; do audit+=(--rom "$r"); done
[[ -f "$bios" ]] && audit+=(--bios "$bios")
"${audit[@]}"

# ---- sign, inside out ----------------------------------------------------------------
# Ad-hoc. Every Mach-O in the bundle is signed before the bundle itself.
find "$app" -type f \( -perm -u+x -o -name '*.dylib' \) | while read -r f; do
    if file -b "$f" | grep -q 'Mach-O'; then
        codesign --force --sign - --timestamp=none "$f"
    fi
done
codesign --force --sign - --timestamp=none "$app"
codesign --verify --strict --verbose=2 "$app"

# Files dated in the future can lock up Zig 0.17.1 (src/game_build.cpp,
# use_past_dates): two days before the commit is in the past in every time zone.
python3 - "$stage" "$(git -C "$root" log -1 --format=%ct)" <<'PY'
import os, sys
when = int(sys.argv[2]) - 2 * 86400
for folder, _, files in os.walk(sys.argv[1]):
    for name in files:
        os.utime(os.path.join(folder, name), (when, when), follow_symlinks=False)
PY

# ---- zip, sums, build info ----------------------------------------------------------
zip_path="$out/$name.zip"
rm -f "$zip_path"
(cd "$stage" && zip -qry "$zip_path" Hyperbolic.app recomplauncher.json)

commit() { git -C "$1" rev-parse HEAD; }
cat > "$out/BUILDINFO-macos.json" <<JSON
{
  "name": "Hyperbolic",
  "version": "$version",
  "platform": "macos-arm64",
  "built_utc": "$(date -u +%Y-%m-%dT%H:%M:%SZ)",
  "hyperbolic_commit": "$(commit "$root")",
  "gbarecomp_commit": "$(commit "$root/gbarecomp")",
  "recomp_ui_commit": "$(commit "$root/recomp-ui")",
  "rom_sha1": {
    "log": "a3c8c76742f11fc6a3f6e3fcca20992458cac0b5",
    "log2": "18e0715dec419f3501c301511530d2edcd590f8b",
    "buu": "f1c4b07554d2a3b1ad2f325307051e775ce68087"
  },
  "bios_sha1": "300c20df6731a33952ded8c436f7f186d25d3492",
  "game_kit": "$(tr -d '\n' < "$build/gamekit/KIT_ID")",
  "game_compiler": "$(tr -d '\n' < "$zig_dir/VERSION")",
  "min_macos": "$min_macos",
  "signing": "ad-hoc",
  "toolchain": "$(clang --version | head -1), CMake Release"
}
JSON
(cd "$out" && shasum -a 256 "$name.zip" BUILDINFO-macos.json > SHA256SUMS-macos.txt)
ls -la "$zip_path"
