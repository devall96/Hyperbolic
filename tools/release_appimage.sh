#!/usr/bin/env bash
# The Linux release: build the AppImage inside the AlmaLinux 8 container
# (tools/appimage-builder.Containerfile, glibc 2.28) so it runs on old systems,
# Steam Deck included. Needs podman and appimagetool at
# tools/appimagetool-x86_64.AppImage; no ROM or BIOS (the AppImage carries no
# game code, gbarecomp/docs/GAME_MODULES.md), so GitHub Actions runs it too
# (.github/workflows/linux.yml).
#
#   tools/release_appimage.sh <version>
#
# On a developer machine, HYPERBOLIC_ROM_DIR (the folder holding "DBZ Buu",
# "DBZ LoG2" and "DBZ LoG") and HYPERBOLIC_BIOS make the audit look for the
# ROMs' and the BIOS's bytes too; they are mounted read-only and only read.
set -euo pipefail
version="${1:?usage: tools/release_appimage.sh <version>}"
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
image=hyperbolic-appimage-builder

extra=()
if [[ -n "${HYPERBOLIC_ROM_DIR:-}" && -d "$HYPERBOLIC_ROM_DIR" ]]; then
    extra+=(-v "$(readlink -f "$HYPERBOLIC_ROM_DIR"):/roms:ro" -e HYPERBOLIC_ROM_DIR=/roms)
fi
if [[ -n "${HYPERBOLIC_BIOS:-}" && -f "$HYPERBOLIC_BIOS" ]]; then
    extra+=(-v "$(readlink -f "$HYPERBOLIC_BIOS"):/bios.bin:ro" -e HYPERBOLIC_BIOS=/bios.bin)
fi

podman build -t "$image" -f "$root/tools/appimage-builder.Containerfile" "$root/tools"
# A separate build tree, so the host's (newer-glibc) objects are never reused.
# libstdc++ is linked in: the player's system only needs glibc and libgcc_s.
podman run --rm --userns=keep-id -v "$root:/src" -w /src "${extra[@]}" \
    -e APPIMAGE_WORK=/src/build-appimage-el8 \
    -e HYPERBOLIC_LDFLAGS="-static-libstdc++" \
    -e AUDIT_HOME="$HOME" -e AUDIT_USER="$(id -un)" \
    -e APPIMAGETOOL=/src/tools/appimagetool-x86_64.AppImage \
    "$image" tools/package_appimage.sh "$version"
