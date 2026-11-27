#!/usr/bin/env python3
"""Smoke run: start one game with scripted button presses and save a contact
sheet of what it showed.

    python tools/smoke_run.py --rom <rom> [--frames 9000] [--every 400] [--start 300]
                              [--script my.txt] [--out build/captures/<name>]

The default script presses START every 240 frames and A every 24 frames from
--start on, which gets all three games from boot through their menus and
opening dialogue into play. Captures hold game graphics: they go under
build/captures, which git ignores. Needs Pillow for the sheet.
"""
import argparse
import glob
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def mash_script(path, start, end):
    lines = []
    f = start
    while f < end:
        lines.append("%d %s" % (f, "START" if (f - start) % 240 == 0 else "A"))
        lines.append("%d NONE" % (f + 6))
        f += 24
    with open(path, "w", newline="\n") as out:
        out.write("\n".join(lines) + "\n")


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--exe", default=os.path.join(ROOT, "build", "Hyperbolic.exe"))
    ap.add_argument("--rom", required=True)
    ap.add_argument("--frames", type=int, default=9000)
    ap.add_argument("--every", type=int, default=400)
    ap.add_argument("--start", type=int, default=300)
    ap.add_argument("--script")
    ap.add_argument("--out")
    ap.add_argument("--size", default="480x320")
    ap.add_argument("--enable", action="append", default=[], metavar="PACKAGE/FEATURE",
                    help="switch a mod feature on for this run (mods/state.toml is put back after)")
    ap.add_argument("--cols", type=int, default=6, help="columns in the contact sheet")
    ap.add_argument("extra", nargs="*", help="more arguments for Hyperbolic (after --)")
    args = ap.parse_args()

    name = os.path.splitext(os.path.basename(args.rom))[0].replace(" ", "_")
    out = args.out or os.path.join(ROOT, "build", "captures", name)
    out = os.path.abspath(out)   # the game runs from its own folder
    args.rom = os.path.abspath(args.rom)
    if args.script:
        args.script = os.path.abspath(args.script)
    os.makedirs(out, exist_ok=True)
    for old in glob.glob(os.path.join(out, "frame_*.png")):
        os.remove(old)
    script = args.script
    if not script:
        script = os.path.join(out, "mash.txt")
        mash_script(script, args.start, args.frames)
    cmd = [args.exe, "--game", args.rom, "--volume", "0", "--uncapped",
           "--capture-out", out, "--capture-size", args.size,
           "--capture-from", str(args.every), "--capture-to", str(args.frames),
           "--capture-every", str(args.every), "--capture-format", "png",
           "--input-script", script, "--exit-at-frame", str(args.frames)] + args.extra
    state = os.path.join(os.path.dirname(os.path.abspath(args.exe)), "mods", "state.toml")
    saved = open(state).read() if os.path.exists(state) else None
    if args.enable:
        text = "format_version = 1\n"
        for item in args.enable:
            package, feature = item.split("/")
            text += '\n[[feature]]\npackage_id = "%s"\nid = "%s"\nenabled = true\n' % (package, feature)
        os.makedirs(os.path.dirname(state), exist_ok=True)
        with open(state, "w", newline="\n") as f:
            f.write(text)
    try:
        with open(os.path.join(out, "run.log"), "w") as log:
            code = subprocess.call(cmd, stdout=log, stderr=subprocess.STDOUT)
    finally:
        if args.enable:
            if saved is None:
                os.remove(state)
            else:
                with open(state, "w", newline="\n") as f:
                    f.write(saved)
    text = open(os.path.join(out, "run.log"), errors="replace").read()
    for line in text.splitlines():
        if any(k in line for k in ("bios_backend", "self_heal_coverage", "session_health",
                                   "final_pc", "[hyperbolic]", "rror")):
            print(line)
    print("exit", code)

    try:
        from PIL import Image, ImageDraw
    except ImportError:
        print("Pillow not installed: no contact sheet")
        return code
    frames = sorted(glob.glob(os.path.join(out, "frame_*.png")))
    if frames:
        cols = args.cols
        rows = (len(frames) + cols - 1) // cols
        w0, h0 = Image.open(frames[0]).size
        tw = 1440 // cols - 4
        th = tw * h0 // w0
        sheet = Image.new("RGB", (cols * (tw + 4), rows * (th + 16)), "black")
        draw = ImageDraw.Draw(sheet)
        for i, f in enumerate(frames):
            im = Image.open(f).convert("RGB").resize((tw, th))
            x, y = (i % cols) * (tw + 4), (i // cols) * (th + 16)
            sheet.paste(im, (x, y + 14))
            draw.text((x + 2, y), os.path.basename(f)[6:12], fill="white")
        sheet.save(os.path.join(out, "sheet.png"))
        print("sheet:", os.path.join(out, "sheet.png"))
    return code


if __name__ == "__main__":
    sys.exit(main())
