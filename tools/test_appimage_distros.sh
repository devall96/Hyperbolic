#!/usr/bin/env bash
# Smoke-test the AppImage on older and other distros in podman containers.
#
#   tools/test_appimage_distros.sh <Hyperbolic.AppImage> [rom dir] [bios]
#
# [rom dir] holds "DBZ Buu", "DBZ LoG2" and "DBZ LoG" with the USA ROMs (the
# layout of a developer machine). In each container, with the ROMs and BIOS:
# build all three games from them with the AppImage's own game kit (--prepare
# with one --game= per ROM, as RecompLauncher does), run each headless for
# 1200 frames and compare the last frame with every other distro's. Without
# them (GitHub Actions): build and load a stand-in module with the game kit
# (--kit-selftest). Then, either way, open the game picker on a virtual
# 1280x800 X display (the Steam Deck's size) and check it stays up for 10 s,
# which exercises SDL loading X11/OpenGL from that distro. The ROMs and BIOS
# are mounted read-only and never leave this machine.
set -uo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
appimage="$(readlink -f "${1:?usage: tools/test_appimage_distros.sh <AppImage> [rom dir] [bios]}")"
rom_dir="$(readlink -f "${2:-$root/..}" 2>/dev/null || true)"
bios="$(readlink -f "${3:-$root/../Frog/gbarecomp/bios/gba_bios.bin}" 2>/dev/null || true)"
buu="$rom_dir/DBZ Buu/Dragon Ball Z - Buu's Fury (USA).gba"
log2="$rom_dir/DBZ LoG2/Dragon Ball Z - The Legacy of Goku II (USA).gba"
log="$rom_dir/DBZ LoG/Dragon Ball Z - The Legacy of Goku (USA).gba"
mounts=()
if [[ -f "$buu" && -f "$log2" && -f "$log" && -f "$bios" ]]; then
    mounts=(-v "$buu:/rom-buu:ro" -v "$log2:/rom-log2:ro" -v "$log:/rom-log:ro" -v "$bios:/bios:ro")
else
    echo "no ROMs/BIOS: checking the game kit with --kit-selftest instead of playing"
fi
out="$(mktemp -d)"
trap 'rm -rf "$out"' EXIT

apt_deps='export DEBIAN_FRONTEND=noninteractive; apt-get update -qq && apt-get install -y -qq libgl1 xvfb xauth >/dev/null'
dnf_deps='dnf install -y -q mesa-libGL mesa-dri-drivers xorg-x11-server-Xvfb xorg-x11-xauth which util-linux >/dev/null'
# Debian 11 has moved to the archive mirror.
deb11_deps="sed -i 's#deb.debian.org#archive.debian.org#g; /security/d' /etc/apt/sources.list; $apt_deps"
pac_deps='pacman -Sy --noconfirm --needed mesa xorg-server-xvfb xorg-xauth >/dev/null'

# image | deps | label
distros=(
  "docker.io/library/ubuntu:20.04|$apt_deps|Ubuntu 20.04 (glibc 2.31)"
  "docker.io/library/debian:11|$deb11_deps|Debian 11 (glibc 2.31, Steam Runtime 3 base)"
  "docker.io/library/ubuntu:22.04|$apt_deps|Ubuntu 22.04 (glibc 2.35)"
  "docker.io/library/almalinux:8|$dnf_deps|AlmaLinux 8 (glibc 2.28, the build base)"
  "docker.io/library/fedora:36|$dnf_deps|Fedora 36 (glibc 2.35)"
  "docker.io/library/fedora:latest|$dnf_deps|Fedora latest"
  "docker.io/library/archlinux:latest|$pac_deps|Arch latest (SteamOS 3 base)"
)
[[ -n "${DISTROS:-}" ]] && mapfile -t distros < <(printf '%s\n' "${distros[@]}" | grep -E "$DISTROS")

# Runs inside the container as root; /app is the AppImage, /out the results.
inner='
set -u
eval "$DEPS" || { echo "DEPS_FAILED"; exit 3; }
cp /app/Hyperbolic.AppImage /tmp/hb.AppImage
export APPIMAGE_EXTRACT_AND_RUN=1 HYPERBOLIC_HOME=/tmp/home
mkdir -p /tmp/home/roms /tmp/home/bios
ldd_out=$(cd /tmp && /tmp/hb.AppImage --appimage-extract >/dev/null 2>&1; ldd /tmp/squashfs-root/usr/lib/hyperbolic/Hyperbolic 2>&1 | grep -i "not found")
[ -n "$ldd_out" ] && echo "MISSING_LIBS: $ldd_out"
if [ -f /rom-buu ]; then
    for g in buu log2 log; do cp /rom-$g /tmp/home/roms/$g.gba; done
    cp /bios /tmp/home/bios/gba_bios.bin
    timeout 1800 /tmp/hb.AppImage --prepare --game=/tmp/home/roms/log.gba --game=/tmp/home/roms/log2.gba \
        --game=/tmp/home/roms/buu.gba > /out/prepare.log 2>&1
    echo "PREPARE_EXIT=$?"
    all=0
    for g in buu log2 log; do
        SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy timeout 180 /tmp/hb.AppImage --game /tmp/home/roms/$g.gba \
            --no-window --frames 1200 --dump-bmp /out/$g.bmp --save-path /tmp/scratch-$g.sav > /out/headless-$g.log 2>&1
        rc=$?; echo "HEADLESS_$g=$rc"; [ $rc = 0 ] || all=$rc
        grep -o "self_heal_coverage=[A-Z_]*" /out/headless-$g.log | head -1
    done
    echo "HEADLESS_EXIT=$all"
else
    timeout 300 /tmp/hb.AppImage --kit-selftest > /out/selftest.log 2>&1
    echo "HEADLESS_EXIT=$?"
    echo "self_heal_coverage=KIT_SELFTEST"
fi
SDL_AUDIODRIVER=dummy xvfb-run -a -s "-screen 0 1280x800x24" timeout 10 /tmp/hb.AppImage > /out/gui.log 2>&1
echo "GUI_EXIT=$?"
'

printf '%-48s %-10s %-10s %-14s %s\n' DISTRO HEADLESS GUI COVERAGE FRAMES
declare -A ref=()
fails=0
for entry in "${distros[@]}"; do
    IFS='|' read -r image deps label <<<"$entry"
    d="$out/$(echo "$image" | tr '/:' '__')"; mkdir -p "$d"
    podman run --rm -v "$appimage:/app/Hyperbolic.AppImage:ro" "${mounts[@]}" \
        -v "$d:/out" -e DEPS="$deps" "$image" sh -c "$inner" > "$d/run.txt" 2>&1
    h=$(sed -n 's/^HEADLESS_EXIT=//p' "$d/run.txt"); g=$(sed -n 's/^GUI_EXIT=//p' "$d/run.txt")
    # Every game must be fully static (no interpreted code, no missed functions).
    cov=$(grep -o 'self_heal_coverage=[A-Z_]*' "$d/run.txt" | sed 's/.*=//' | sort -u | paste -sd, -)
    frames="-"
    if [[ ${#mounts[@]} -gt 0 ]]; then
        frames="match"
        for game in buu log2 log; do
            if [[ ! -f "$d/$game.bmp" ]]; then frames="NO $game"; continue; fi
            sum=$(sha1sum "$d/$game.bmp" | cut -c1-12)
            [[ -z "${ref[$game]:-}" ]] && ref[$game]=$sum
            [[ "$sum" == "${ref[$game]}" ]] || frames="DIFFERS ($game)"
        done
    fi
    hs="FAIL"; [[ "$h" == 0 ]] && hs="ok"
    gs="FAIL"; [[ "$g" == 124 ]] && gs="ok (up)"   # 124: still running when timeout stopped it
    grep -q '^MISSING_LIBS' "$d/run.txt" && gs="$gs, libs!"
    printf '%-48s %-10s %-10s %-14s %s\n' "$label" "$hs" "$gs" "${cov:--}" "$frames"
    if [[ "$hs" != ok || "$g" != 124 || ( "$frames" != match && "$frames" != - ) ||
          ( "$cov" != FULLY_STATIC && "$cov" != KIT_SELFTEST ) ]]; then
        fails=$((fails + 1))
        echo "---- $label"; tail -15 "$d/run.txt"; tail -15 "$d/gui.log" 2>/dev/null
        tail -15 "$d"/prepare.log "$d"/selftest.log "$d"/headless-*.log 2>/dev/null; echo "----"
    fi
done
exit $((fails > 0))
