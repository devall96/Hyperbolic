"""Write a gbarecomp-keyinput-v1 input trace for one game's perf route.

Each route starts from power-on with a fresh save and has three parts:

  mash   START every 240 frames and A every 24: logos, title, file select, new game
  talk   A every 24 frames only: opening dialogue (START would open the pause menu)
  walk   a direction held for 90 frames at a time (right, down, left, up) with an
         A tap (the attack button) every 60 frames: moving around the first area

The frame numbers were found with tools/smoke_run.py and are checked by
tools/perf/run_suite.ps1 -Check, which saves a picture at each segment start.

Usage: python -I make_trace.py --game buu OUT.txt [--print-segments] [--print-frames]
"""
import argparse

KEY_A, KEY_B, KEY_START = 1 << 0, 1 << 1, 1 << 3
KEY_RIGHT, KEY_LEFT, KEY_UP, KEY_DOWN = 1 << 4, 1 << 5, 1 << 6, 1 << 7
ALL_UP = 0x03FF
DIRS = [KEY_RIGHT, KEY_DOWN, KEY_LEFT, KEY_UP]

# mash_start: first press. talk_start: START presses stop. walk_start: walking begins.
# frames: length of the run. segments: name -> first frame (for the report).
ROUTES = {
    # Buu's Fury: BIOS logo, then the title by f1185; file select f1285; intro
    # scenes and the chapter card to f5285; Snake Way dialogue to f7085; then
    # free movement. (The game ran without the BIOS logo until all three games
    # were moved to the player's BIOS: every frame here is 285 later than then.)
    "buu": dict(mash_start=1225, talk_start=5285, walk_start=7185, frames=11085,
                segments=[("boot", 0), ("menus", 1185), ("intro_scenes", 1685),
                          ("dialogue", 5285), ("overworld", 7185)]),
    # The Legacy of Goku II: BIOS logo and publisher logos to f1500; title and
    # new game to f2300; opening dialogue; then free movement.
    "log2": dict(mash_start=300, talk_start=2300, walk_start=3400, frames=8400,
                 segments=[("boot", 0), ("menus", 1500), ("dialogue", 2300),
                           ("overworld", 3400)]),
    # The Legacy of Goku: logos and title to f1300; story text to f2600; the
    # beach, with Master Roshi's dialogue coming up while walking.
    "log": dict(mash_start=300, talk_start=2300, walk_start=2700, frames=7800,
                segments=[("boot", 0), ("menus", 1200), ("story_text", 1400),
                          ("overworld", 2700)]),
}


def keys_at(route, f):
    if f < route["mash_start"]:
        return ALL_UP
    if f < route["walk_start"]:
        t = f - route["mash_start"]
        if t % 24 >= 6:
            return ALL_UP
        start = f < route["talk_start"] and (t // 24) % 10 == 0
        return ALL_UP & ~(KEY_START if start else KEY_A)
    t = f - route["walk_start"]
    btn = DIRS[(t // 90) % 4]
    if t % 60 < 2:
        btn |= KEY_A
    return ALL_UP & ~btn


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("out", nargs="?")
    ap.add_argument("--game", required=True, choices=sorted(ROUTES))
    ap.add_argument("--print-segments", action="store_true",
                    help="print the segment spec for frametime_report.py and exit")
    ap.add_argument("--print-frames", action="store_true", help="print the run length and exit")
    a = ap.parse_args()
    route = ROUTES[a.game]
    if a.print_segments:
        segs = route["segments"]
        parts = []
        for i, (name, first) in enumerate(segs):
            last = segs[i + 1][1] if i + 1 < len(segs) else ""
            parts.append("%s:%d-%s" % (name, first, last))
        print(",".join(parts))
        return
    if a.print_frames:
        print(route["frames"])
        return
    rows, last = [], None
    for f in range(route["frames"]):
        k = keys_at(route, f)
        if k != last:
            rows.append("%d,0x%04X" % (f, k))
            last = k
    with open(a.out, "w", newline="\n") as fh:
        fh.write("# gbarecomp-keyinput-v1\n# frame,keyinput_active_low\n")
        fh.write("\n".join(rows) + "\n")
    print("wrote %d events over %d frames -> %s" % (len(rows), route["frames"], a.out))


if __name__ == "__main__":
    main()
