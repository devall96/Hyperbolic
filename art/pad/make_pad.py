#!/usr/bin/env python3
"""Draws the handheld shown on the Controls page: an original, generic
landscape handheld in Hyperbolic's colours.

    python art/pad/make_pad.py

It replaces the photograph of a Game Boy Advance (with its wordmark) that the
shared launcher library ships as pad_gba.tga: no product photo, no logo, no
wordmark. Made from this script alone (needs Pillow). Writes pad_gba.tga
(320x209, 32-bit, the size the launcher expects) next to the script.
"""
import os

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
W, H, SS = 320, 209, 4
BODY, BODY_EDGE = (0x1E, 0x1E, 0x3C), (0x3A, 0x3A, 0x66)
BEZEL, SCREEN = (0x0B, 0x0B, 0x1A), (0x15, 0x15, 0x2B)
ORANGE, GOLD, GREY = (0xFF, 0x8A, 0x1F), (0xFFD23F >> 16, (0xFFD23F >> 8) & 255, 0xFFD23F & 255), (0x9A, 0x96, 0xB0)


def main():
    img = Image.new("RGBA", (W * SS, H * SS), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)

    def box(x0, y0, x1, y1, r, fill, outline=None, width=0):
        d.rounded_rectangle([x0 * SS, y0 * SS, x1 * SS, y1 * SS], radius=r * SS, fill=fill,
                            outline=outline, width=width * SS)

    def dot(cx, cy, r, fill, outline=None, width=0):
        d.ellipse([(cx - r) * SS, (cy - r) * SS, (cx + r) * SS, (cy + r) * SS], fill=fill,
                  outline=outline, width=width * SS)

    # Shoulder buttons peeking over the top edge.
    box(22, 22, 96, 60, 14, BODY_EDGE)
    box(224, 22, 298, 60, 14, BODY_EDGE)
    # Body.
    box(8, 34, 312, 186, 44, BODY, BODY_EDGE, 3)
    # Screen.
    box(88, 52, 232, 152, 10, BEZEL)
    box(98, 60, 222, 144, 4, SCREEN)
    # A small hyperbola on the screen, the project's mark.
    import math
    cx, cy, a = 160, 102, 9
    for side in (-1, 1):
        pts = []
        for i in range(-30, 31):
            t = i / 30 * 1.5
            pts.append(((cx + side * a * math.cosh(t)) * SS, (cy + a * math.sinh(t)) * SS))
        d.line(pts, fill=ORANGE + (255,), width=3 * SS, joint="curve")
    # D-pad.
    box(34, 96, 74, 110, 4, BEZEL)
    box(47, 83, 61, 123, 4, BEZEL)
    # Face buttons.
    dot(258, 110, 12, ORANGE, BEZEL, 2)
    dot(286, 92, 12, GOLD, BEZEL, 2)
    # Start / Select.
    box(40, 150, 60, 158, 4, GREY)
    box(40, 164, 60, 172, 4, GREY)
    # Speaker.
    for i in range(4):
        box(262, 148 + i * 7, 290, 151 + i * 7, 1, BEZEL)

    out = img.resize((W, H), Image.LANCZOS)
    out.save(os.path.join(HERE, "pad_gba.tga"))
    print("pad written to", HERE)


if __name__ == "__main__":
    main()
