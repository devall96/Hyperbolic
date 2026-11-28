#!/usr/bin/env python3
"""Draws the website's own artwork: the banner and the link-preview card.

    python art/site/make_site_art.py

Needs Pillow, the Bangers and Kanit fonts in third_party/fonts and the app icon
(art/icon/make_icon.py): the icon, the name and the games' three marks on deep indigo. Writes
docs/art/banner.png (1280x360) and docs/art/social-card.png (1200x630), and
copies the icon to docs/art/icon.png and docs/art/favicon.png.
"""
import math
import os

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
FONT = os.path.join(ROOT, "third_party", "fonts", "Bangers", "Bangers-Regular.ttf")
FONT_BODY = os.path.join(ROOT, "third_party", "fonts", "Kanit", "Kanit-Regular.ttf")
BG_TOP, BG_BOTTOM = (0x1E, 0x1E, 0x3C), (0x0B, 0x0B, 0x1A)
ORANGE, GOLD, TEXT, MUTED = (0xFF, 0x8A, 0x1F), (0xFF, 0xD2, 0x3F), (0xF2, 0xEE, 0xE6), (0x9A, 0x96, 0xB0)
# One accent per game card, as in the picker.
GAME_COLOURS = [(0xF8, 0xD8, 0x30), (0x70, 0xD0, 0xF8), (0xF8, 0x78, 0xB8)]


def lerp(a, b, t):
    return tuple(round(a[i] + (b[i] - a[i]) * t) for i in range(3))


def hyperbola(d, cx, cy, size, width, colour_a, colour_b, ss):
    a = size * 0.32
    tmax = math.acosh(size / a)
    for side in (-1, 1):
        pts = []
        for i in range(161):
            t = -tmax + 2 * tmax * i / 160
            pts.append((cx + side * a * math.cosh(t), cy + a * math.sinh(t), abs(t) / tmax))
        for (x0, y0, u), (x1, y1, _) in zip(pts, pts[1:]):
            d.line([(x0 * ss, y0 * ss), (x1 * ss, y1 * ss)], fill=lerp(colour_a, colour_b, u), width=width * ss)
        for x, y, u in pts:
            r = width / 2
            d.ellipse([(x - r) * ss, (y - r) * ss, (x + r) * ss, (y + r) * ss], fill=lerp(colour_a, colour_b, u))


def canvas(w, h, ss=2):
    img = Image.new("RGB", (w * ss, h * ss))
    d = ImageDraw.Draw(img)
    for y in range(h * ss):
        d.line([(0, y), (w * ss, y)], fill=lerp(BG_TOP, BG_BOTTOM, y / (h * ss - 1)))
    return img, d, ss


def card(w, h, name_size, tag_size, tagline, out):
    img, d, ss = canvas(w, h)
    # Faint asymptotes across the whole picture, and three small marks in the games' colours.
    d.line([(0, 0), (w * ss, h * ss)], fill=(0x2A, 0x2A, 0x50), width=2 * ss)
    d.line([(0, h * ss), (w * ss, 0)], fill=(0x2A, 0x2A, 0x50), width=2 * ss)
    mark = h * 0.30
    cx = w * 0.20
    # The app icon as the mark.
    icon = Image.open(os.path.join(ROOT, "art", "icon", "hyperbolic_1024.png")).convert("RGBA")
    side = int(mark * 2 * ss)
    icon = icon.resize((side, side), Image.LANCZOS)
    img.paste(icon, (int((cx - mark) * ss), int((h * 0.5 - mark) * ss)), icon)
    name = ImageFont.truetype(FONT, name_size * ss)
    tag = ImageFont.truetype(FONT_BODY, tag_size * ss)
    x = (cx + mark + w * 0.05) * ss
    d.text((x, (h * 0.5 - name_size * 0.78) * ss), "Hyperbolic", font=name, fill=TEXT)
    d.text((x + 4 * ss, (h * 0.5 + name_size * 0.42) * ss), tagline, font=tag, fill=MUTED)
    for i, colour in enumerate(GAME_COLOURS):
        hyperbola(d, w - (3 - i) * h * 0.13 - h * 0.02, h * 0.86, h * 0.045, max(2, int(h * 0.008)), colour, colour, ss)
    img.resize((w, h), Image.LANCZOS).save(out)
    print("wrote", out)


def main():
    art = os.path.join(ROOT, "docs", "art")
    os.makedirs(art, exist_ok=True)
    card(1280, 360, 104, 26, "Three GBA action RPGs, recompiled for PC from your own ROMs", os.path.join(art, "banner.png"))
    card(1200, 630, 120, 30, "Three GBA action RPGs, recompiled for PC", os.path.join(art, "social-card.png"))
    icons = os.path.join(ROOT, "art", "icon")
    Image.open(os.path.join(icons, "hyperbolic_256.png")).save(os.path.join(art, "icon.png"))
    Image.open(os.path.join(icons, "hyperbolic_64.png")).save(os.path.join(art, "favicon.png"))


if __name__ == "__main__":
    main()
