#!/usr/bin/env bash
# The engine's own tests, with mods and HQ2x as in Hyperbolic.
#
#   scripts/engine-tests.sh BUILD_DIR [CMAKE_ARG...]     exit status 0: all passed, and the menu tests really ran
#
# Two builds: the whole suite without recomp-ui, then with it the tests that need it, the in-game menu's among them.
# Needs CMake, Ninja, a C++ compiler and SDL2; no ROM, BIOS, display or sound device. ctest lists a test that a build
# leaves out as "Skipped" (gbarecomp/cmake/SkippedTests.cmake says why).
set -euo pipefail
root=$(cd "$(dirname "$0")/.." && pwd)
[ $# -ge 1 ] || { sed -n 's/^# \{0,1\}//p' "$0"; exit 2; }
dir=$1; shift
mkdir -p "$dir"
result=0

configure() {
    build=$1; shift
    cmake -S "$root/gbarecomp" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
        -DGBARECOMP_ENABLE_MODS=ON -DGBARECOMP_ENABLE_HQ2X=ON "$@"
}

configure "$dir/engine" "$@"
# The shared cores bring tests of their own, which "all" leaves out.
shared=$(ninja -C "$dir/engine" -t targets all | grep -oE '^shared-[a-z]+/all' | sort -u || true)
cmake --build "$dir/engine" --target all $shared
ctest --test-dir "$dir/engine" --output-on-failure -j 4 || result=1

menu="gba_menu_input_contract gba_controller_menu_contract gba_touch_controls_contract"
ui="$menu gba_display_contract gba_fps_overlay_contract mod_resource_ui_tests mod_diagnostics_ui_tests mod_native_save_path"
configure "$dir/ui" -DGBARECOMP_RUNTIME_UI_ROOT="$root/recomp-ui" "$@"
# One after the other: each copies the menu's fonts to the same place.
for name in $ui; do
    target=${name%_tests}_tests
    # Not in this build: ctest lists it as skipped.
    if ninja -C "$dir/ui" -t query "$target" >/dev/null 2>&1; then cmake --build "$dir/ui" --target "$target"; fi
done
ctest --test-dir "$dir/ui" --output-on-failure -j 4 -R "^($(echo $ui | tr ' ' '|'))\$" | tee "$dir/ui-tests.txt" || result=1
for name in $menu; do
    grep -qE "Test +#[0-9]+: $name \.* +Passed" "$dir/ui-tests.txt" || { echo "FAIL  $name didn't pass, or didn't run"; result=1; }
done
exit $result
