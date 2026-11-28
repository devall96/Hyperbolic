#!/usr/bin/env python3
"""Builds Hyperbolic's icon set from the beam-clash artwork.

    python art/icon/make_icon.py

Source: art/icon/source/beam_clash_gemini.jpg, 1024 x 1024, generated with
Google Gemini on 28 Nov 2026 at devall96's direction (two energy beams curving
in like the arms of a hyperbola and meeting in a burst; prompt in
art/icon/source/README.md). This script only crops it to a rounded square and
scales it. Writes hyperbolic_<size>.png, hyperbolic.ico and brand_game.tga next
to the script. Needs Pillow.
"""
import os

from PIL import Image, ImageDraw, ImageEnhance, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
SOURCE = os.path.join(HERE, "source", "beam_clash_gemini.jpg")
# Crop a little in from the edges: the beams' outer tails are faint and the
# burst should sit larger in small icons.
ZOOM = 1.12


def master():
    src = Image.open(SOURCE).convert("RGB")
    w, h = src.size
    side = round(min(w, h) / ZOOM)
    left, top = (w - side) // 2, (h - side) // 2
    return src.crop((left, top, left + side, top + side))


def draw(art, size):
    ss = 4
    n = size * ss
    img = art.resize((n, n), Image.LANCZOS)
    if size <= 48:
        # Small sizes: lift the glow so the beams don't go muddy.
        img = ImageEnhance.Contrast(img).enhance(1.15)
        img = ImageEnhance.Brightness(img).enhance(1.1)
    mask = Image.new("L", (n, n), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, n - 1, n - 1], radius=round(n * 0.22), fill=255)
    out = img.convert("RGBA")
    out.putalpha(mask)
    out = out.resize((size, size), Image.LANCZOS)
    if size <= 48:
        out = out.filter(ImageFilter.UnsharpMask(radius=1, percent=60, threshold=2))
    return out


def main():
    art = master()
    sizes = [16, 32, 48, 64, 128, 256, 512, 1024]
    images = {s: draw(art, s) for s in sizes}
    for s, im in images.items():
        im.save(os.path.join(HERE, "hyperbolic_%d.png" % s))
    # Each .ico size from its own render, not one image scaled by Pillow.
    images[256].save(os.path.join(HERE, "hyperbolic.ico"),
                     sizes=[(s, s) for s in (16, 32, 48, 64, 128, 256)],
                     append_images=[images[s] for s in (16, 32, 48, 64, 128)])
    images[256].save(os.path.join(HERE, "brand_game.tga"))
    print("icon written to", HERE)


if __name__ == "__main__":
    main()
