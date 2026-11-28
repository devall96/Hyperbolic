"""Run one game's perf route many times, fast, and list game-step stalls.

    python tools/perf/stall_hunt.py --game buu --runs 8 --frames 2200 [--uncapped] [--env NAME=VALUE ...]

Each run uses the same input trace as run_suite.ps1 and a fresh save, and dumps
GBARECOMP_FRAME_PHASE. Printed per run: the slowest game steps (guest_us over
--over-ms) with their frame numbers. Used to find the Buu's Fury stalls on the
real BIOS (docs/PERFORMANCE.md).
"""
import argparse
import csv
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", default="buu")
    ap.add_argument("--runs", type=int, default=8)
    ap.add_argument("--frames", type=int, default=2200)
    ap.add_argument("--over-ms", type=float, default=25.0)
    ap.add_argument("--uncapped", action="store_true")
    ap.add_argument("--label", default="hunt")
    ap.add_argument("--env", action="append", default=[])
    ap.add_argument("--extra", action="append", default=[])
    a = ap.parse_args()

    build = os.path.join(ROOT, "build")
    out = os.path.join(build, "captures", "perf", "stall", a.label)
    os.makedirs(out, exist_ok=True)
    trace = os.path.join(out, "trace.txt")
    subprocess.check_call([sys.executable, "-I", os.path.join(ROOT, "tools", "perf", "make_trace.py"),
                           "--game", a.game, trace], stdout=subprocess.DEVNULL)
    stalls_total = 0
    for r in range(1, a.runs + 1):
        csv_path = os.path.join(out, "run%d.frames.csv" % r)
        save = os.path.join(out, "run%d.sav" % r)
        for p in (csv_path, save):
            if os.path.exists(p):
                os.remove(p)
        env = dict(os.environ)
        env["GBARECOMP_FRAME_PHASE"] = csv_path
        env["GBARECOMP_INPUT_REPLAY"] = trace
        env["GBARECOMP_DIAGNOSTICS"] = "0"
        for kv in a.env:
            k, v = kv.split("=", 1)
            env[k] = v
        args = [os.path.join(build, "Hyperbolic.exe"), "--play", a.game, "--no-launcher", "--window",
                "--volume", "0", "--frames", str(a.frames), "--save-path", save] + a.extra
        if a.uncapped:
            args.append("--uncapped")
        with open(os.path.join(out, "run%d.err.log" % r), "w") as err:
            subprocess.call(args, cwd=build, env=env, stdout=subprocess.DEVNULL, stderr=err, timeout=600)
        if os.path.exists(save):
            os.remove(save)
        slow = []
        if os.path.exists(csv_path):
            with open(csv_path, newline="") as fh:
                for row in csv.DictReader(fh):
                    g = int(row["guest_us"]) / 1000.0
                    if g > a.over_ms:
                        slow.append((int(row["frame"]), round(g, 1)))
        stalls_total += len(slow)
        print("run %d: %d slow game steps %s" % (r, len(slow), slow[:8]), flush=True)
    print("total slow game steps: %d over %d runs" % (stalls_total, a.runs))


if __name__ == "__main__":
    main()
