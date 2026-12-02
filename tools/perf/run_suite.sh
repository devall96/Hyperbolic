#!/usr/bin/env bash
# Hyperbolic frame-time suite on Linux and the Steam Deck: the counterpart of
# tools/perf/run_suite.ps1. Windowed, real presents, scripted input.
#
# For each game: cold starts (the runtime's recomp_cache cleared first) and
# warm starts. Every run replays that game's route (tools/perf/make_trace.py)
# from power-on with a fresh scratch save. Every presented frame's phase timing
# goes to a CSV (GBARECOMP_FRAME_PHASE); tools/perf/frametime_report.py turns
# the CSVs into 1% and 0.1% lows, frame-time percentiles, hitch counts (over 25,
# 33, 50 and 100 ms), stutter and pacing, per segment, and compares with the
# game's Linux baseline (tools/perf/baseline_linux_<game>.json) when there is
# one. The Windows baselines are another machine and OS: they are not used here.
#
#   tools/perf/run_suite.sh [-g buu|log2|log|all] [-l label] [-e exe] [-r repeats]
#                           [--save-baseline] [--no-baseline]
#
# -e is the Hyperbolic program to time: build/Hyperbolic (a source build), or the
# copy the AppImage keeps in ~/.local/share/Hyperbolic/Hyperbolic (start the
# AppImage once first, and set HYPERBOLIC_KIT_DIR to its game kit if a game
# still needs building: run the AppImage once per game instead). The games
# must already be built (native/), and the ROMs and BIOS chosen in that folder.
#
# Results: build/captures/perf/<label>/<game>/ (git-ignored). Needs a display;
# close other programs, which make the numbers noisier.
set -uo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$(cd "$here/../.." && pwd)"
game=all; label="$(date +%Y%m%d-%H%M%S)"; exe="$root/build/Hyperbolic"; repeats=2
save_baseline=0; no_baseline=0
while [[ $# -gt 0 ]]; do
    case "$1" in
        -g) game="$2"; shift 2 ;;
        -l) label="$2"; shift 2 ;;
        -e) exe="$(readlink -f "$2")"; shift 2 ;;
        -r) repeats="$2"; shift 2 ;;
        --save-baseline) save_baseline=1; shift ;;
        --no-baseline) no_baseline=1; shift ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done
[[ -x "$exe" ]] || { echo "no program at $exe (-e)" >&2; exit 2; }
work="$(dirname "$exe")"
if [[ "$game" == all ]]; then games=(log log2 buu); else games=("$game"); fi
worst=0

for g in "${games[@]}"; do
    out="$root/build/captures/perf/$label/$g"
    mkdir -p "$out"
    baseline="$here/baseline_linux_$g.json"
    trace="$out/input_trace.txt"
    python3 -I "$here/make_trace.py" --game "$g" "$trace" >/dev/null
    frames="$(python3 -I "$here/make_trace.py" --game "$g" --print-frames)"
    segments="$(python3 -I "$here/make_trace.py" --game "$g" --print-segments)"
    csvs=()
    runs=()
    for kind in cold warm; do for i in $(seq 1 "$repeats"); do runs+=("$kind$i"); done; done
    for run in "${runs[@]}"; do
        [[ "$run" == cold* ]] && rm -rf "$work/recomp_cache"
        save="$out/$run.sav"; rm -f "$save"
        csv="$out/$run.frames.csv"
        start=$(date +%s%N)
        (cd "$work" && GBARECOMP_FRAME_PHASE="$csv" GBARECOMP_PRESENT_CADENCE=1 \
            GBARECOMP_PRESENT_CADENCE_DUMP="$out/$run.present.csv" GBARECOMP_INPUT_REPLAY="$trace" \
            GBARECOMP_DIAGNOSTICS=0 timeout $((frames / 50 + 90)) "$exe" --play "$g" --no-launcher --window \
            --volume 0 --frames "$frames" --save-path "$save" > "$out/$run.log" 2> "$out/$run.err.log")
        rc=$?
        [[ $rc == 124 ]] && echo "$g $run TIMEOUT"
        ms=$(( ($(date +%s%N) - start) / 1000000 ))
        printf '%s %s: exit=%s wall=%d.%ds csv=%s\n' "$g" "$run" "$rc" $((ms / 1000)) $((ms % 1000 / 100)) \
            "$([[ -f "$csv" ]] && echo True || echo False)"
        rm -f "$save"
        [[ -f "$csv" ]] && csvs+=("$run.frames.csv")
    done
    if [[ ${#csvs[@]} -eq 0 ]]; then echo "$g: no frame CSVs captured"; worst=2; continue; fi
    args=("${csvs[@]}" --segments "$segments" --skip 30 --json report.json --md report.md)
    if [[ -f "$baseline" && $save_baseline == 0 && $no_baseline == 0 ]]; then
        args+=(--baseline "$baseline")
    elif [[ ! -f "$baseline" ]]; then
        echo "$g: no Linux baseline yet ($baseline); --save-baseline makes one"
    fi
    (cd "$out" && python3 -I "$here/frametime_report.py" "${args[@]}" >/dev/null); code=$?
    echo "$g: report $out/report.md (exit $code)"
    (( code > worst )) && worst=$code
    if [[ $save_baseline == 1 ]]; then cp "$out/report.json" "$baseline"; echo "baseline saved: $baseline"; fi
done
exit $worst
