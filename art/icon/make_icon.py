#!/usr/bin/env python3
"""Draws Hyperbolic's icon: the two branches of a hyperbola on deep indigo.

    python art/icon/make_icon.py

Original art, made from this script alone (needs Pillow). Writes
hyperbolic_<size>.png, hyperbolic.ico and brand_game.tga next to the script.
"""
import math
import os

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
BG_TOP, BG_BOTTOM = (0x1E, 0x1E, 0x3C), (0x0B, 0x0B, 0x1A)
ORANGE, GOLD = (0xFF, 0x8A, 0x1F), (0xFF, 0xD2, 0x3F)


def lerp(a, b, t):
    return tuple(round(a[i] + (b[i] - a[i]) * t) for i in range(3))


def draw(size):
    ss = 4  # supersample
    n = size * ss
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    # Rounded square with a vertical gradient.
    grad = Image.new("RGBA", (n, n))
    gd = ImageDraw.Draw(grad)
    for y in range(n):
        gd.line([(0, y), (n, y)], fill=lerp(BG_TOP, BG_BOTTOM, y / (n - 1)) + (255,))
    mask = Image.new("L", (n, n), 0)
    ImageDraw.Draw(mask).rounded_rectangle([0, 0, n - 1, n - 1], radius=round(n * 0.22), fill=255)
    img.paste(grad, (0, 0), mask)
    d = ImageDraw.Draw(img)
    c = n / 2
    half = n * 0.36
    # Asymptotes, faint.
    w_thin = max(1, round(n * 0.012))
    faint = (0x9A, 0x96, 0xB0, 110)
    d.line([(c - half, c - half), (c + half, c + half)], fill=faint, width=w_thin)
    d.line([(c - half, c + half), (c + half, c - half)], fill=faint, width=w_thin)
    # Branches: x = a cosh t, y = a sinh t, coloured gold at the vertex to orange at the tips.
    a = n * 0.115
    w = max(2, round(n * 0.062))
    steps = 160
    tmax = math.acosh(half / a)
    for side in (-1, 1):
        pts = []
        for i in range(steps + 1):
            t = -tmax + 2 * tmax * i / steps
            pts.append((c + side * a * math.cosh(t), c + a * math.sinh(t), abs(t) / tmax))
        for (x0, y0, u0), (x1, y1, _) in zip(pts, pts[1:]):
            d.line([(x0, y0), (x1, y1)], fill=lerp(GOLD, ORANGE, u0) + (255,), width=w)
        for x, y, u in pts:
            r = w / 2
            d.ellipse([x - r, y - r, x + r, y + r], fill=lerp(GOLD, ORANGE, u) + (255,))
    return img.resize((size, size), Image.LANCZOS)


def main():
    sizes = [16, 32, 48, 64, 128, 256, 512, 1024]
    images = {s: draw(s) for s in sizes}
    for s, im in images.items():
        im.save(os.path.join(HERE, "hyperbolic_%d.png" % s))
    images[256].save(os.path.join(HERE, "hyperbolic.ico"),
                     sizes=[(s, s) for s in (16, 32, 48, 64, 128, 256)])
    images[256].save(os.path.join(HERE, "brand_game.tga"))
    print("icon written to", HERE)


if __name__ == "__main__":
    main()
