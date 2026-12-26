#!/usr/bin/env python3
"""Draws the input mode button's icons: 中 and 英 for a light and a dark taskbar, each also with a shield, for where
nothing typed is learned.

Writes windows/tip/tsf/mode_{zh,en}[_private]_{light,dark}.ico.  Needs Pillow:

    python packaging/build_mode_icons.py

The letters are lines of one weight with round ends, as the icons beside them on the taskbar are.  No font is used.  Each
size up to 32 has numbers of its own, so that the edges of its strokes fall on whole pixels; the larger ones follow the 20's.
"""
import io
import math
import pathlib
import struct

from PIL import Image, ImageChops, ImageDraw

SIZES = (16, 20, 24, 32, 40, 48, 64)
INK = {"light": (26, 26, 26), "dark": (255, 255, 255)}
K = 16                                                  # drawn this much larger, then scaled down

# 中: left, right, top, bottom; the box's top and bottom; the line's weight; the box's round corners
ZH = {16: (3, 14, 1, 15, 3, 10, 1.2, 0.9), 20: (3, 18, 1, 19, 4, 13, 1.45, 1.2),
      24: (3, 21, 1, 23, 5, 16, 1.8, 1.5), 32: (4, 28, 2, 30, 7, 21, 2.3, 2)}
# 英: left, right, top, bottom; 艹's bar, its uprights' foot; the middle upright's top, the box's top, the long bar;
# the box's side, 艹's upright (from the left); weight; corners
EN = {16: (1, 16, 1, 15, 2, 4.9, 5.2, 5, 9, 3, 5, 1.1, 0.8), 20: (2, 19, 1, 19, 3, 6.1, 6, 7, 12, 4, 6, 1.3, 1.1),
      24: (2, 22, 1, 23, 4, 7.4, 7.3, 8, 14, 5, 7, 1.6, 1.3), 32: (3, 29, 2, 30, 5, 9.8, 9.8, 11, 19, 6, 9, 2.1, 1.8)}
# the shield: left, top, right, bottom; weight; where its filled half ends
SHIELD = {16: (10, 9, 16, 16.3, 1.05, 13), 20: (12, 12, 20, 20.4, 1.3, 16),
          24: (14, 14, 24, 24.4, 1.5, 19), 32: (19, 19, 32, 32.5, 2, 25)}


def at(table, n):
    return table[n] if n in table else tuple(v * n / 20 for v in table[20])


class Pen:
    """Lines of one weight with round ends."""

    def __init__(self, n, weight):
        self.weight = weight
        self.mask = Image.new("L", (n * K, n * K), 0)
        self.draw = ImageDraw.Draw(self.mask)

    def line(self, *points):
        r = self.weight * K / 2
        points = [(x * K - 0.5, y * K - 0.5) for x, y in points]
        self.draw.line(points, fill=255, width=round(self.weight * K))
        for x, y in points:
            self.draw.ellipse((x - r, y - r, x + r, y + r), fill=255)

    def bend(self, *points):
        self.line(*bezier(points, 60))


def bezier(points, steps):
    out = []
    for i in range(steps + 1):
        u, p = i / steps, list(points)
        while len(p) > 1:
            p = [((1 - u) * a[0] + u * b[0], (1 - u) * a[1] + u * b[1]) for a, b in zip(p, p[1:])]
        out.append(p[0])
    return out


def corner(x, y, sx, sy, r):
    """A quarter round at (x, y), from the upright side to the level one; sx, sy: the way into the shape."""
    turns = [math.pi / 2 * i / 12 for i in range(12, -1, -1)]
    return [(x + sx * r * (1 - math.sin(w)), y + sy * r * (1 - math.cos(w))) for w in turns]


def zh(n):
    x0, x1, y0, y1, top, bottom, weight, r = at(ZH, n)
    p, h, c = Pen(n, weight), weight / 2, (x0 + x1) / 2
    a, b, u, v = x0 + h, x1 - h, top + h, bottom - h
    box = corner(a, u, 1, 1, r) + corner(b, u, -1, 1, r)[::-1] + corner(b, v, -1, -1, r) + corner(a, v, 1, -1, r)[::-1]
    p.line(*box, box[0])
    p.line((c, y0 + h), (c, y1 - h))
    return p.mask


def en(n):
    x0, x1, y0, y1, bar, foot, stem, box, long, side, upright, weight, r = at(EN, n)
    p, h, c, s = Pen(n, weight), weight / 2, (x0 + x1) / 2, (y1 - y0) / 18
    y = bar + h
    p.line((x0 + 0.3 * s + h, y), (c - 0.45 * s - h, y))                    # 艹, parted in the middle
    p.line((c + 0.45 * s + h, y), (x1 - 0.3 * s - h, y))
    for x in (upright + h, 2 * c - upright - h):
        p.line((x, y0 + h), (x, foot - h))
    a, b, u, v = side + h, 2 * c - side - h, box + h, long + h
    p.line((a, v), *corner(a, u, 1, 1, r), *corner(b, u, -1, 1, r)[::-1], (b, v))
    p.line((x0 + h, v), (x1 - h, v))
    p.line((c, stem), (c, v))
    end = y1 - h - 0.1 * s
    p.bend((c, v), (c - 0.7 * s, v + 4.05 * s), (x0 + 0.7 * s + h * 0.3, end))  # the left foot, out of the upright
    p.bend((c + 1.25 * s, v + 1.75 * s), (c + 4.2 * s, v + 2.9 * s), (x1 - 0.7 * s - h * 0.3, end))     # the right one
    return p.mask


def shield(n):
    """The shield, half filled, and what it covers of the letter: itself and a little around it."""
    x0, y0, x1, y1, weight, middle = at(SHIELD, n)
    p, h, s = Pen(n, weight), weight / 2, n / 20
    x0, y0, x1, y1 = x0 + h, y0 + h, x1 - h, y1 - h * 1.25
    c, high = (x0 + x1) / 2, y1 - y0
    side = bezier([(x1, y0 + high * 0.46), (x1, y0 + high * 0.66), (c + (x1 - c) * 0.62, y0 + high * 0.8), (c, y1)], 24)
    edge = (corner(x0, y0, 1, 1, 0.55 * s) + corner(x1, y0, -1, 1, 0.55 * s)[::-1] + side
            + [(2 * c - x, y) for x, y in side][::-1])
    p.line(*edge, edge[0])
    whole = Image.new("L", p.mask.size, 0)
    ImageDraw.Draw(whole).polygon([(x * K - 0.5, y * K - 0.5) for x, y in edge], fill=255)
    whole = ImageChops.lighter(whole, p.mask)
    half = whole.copy()
    ImageDraw.Draw(half).rectangle((round(middle * K), 0, n * K, n * K), fill=0)
    cover, r = whole.copy(), 0.75 * s * K
    for i in range(32):
        moved = Image.new("L", whole.size, 0)
        moved.paste(whole, (round(r * math.cos(math.tau * i / 32)), round(r * math.sin(math.tau * i / 32))))
        cover = ImageChops.lighter(cover, moved)
    return ImageChops.lighter(p.mask, half), cover


def picture(letter, private, theme, n):
    mask = {"zh": zh, "en": en}[letter](n)
    if private:
        badge, cover = shield(n)
        mask = ImageChops.lighter(ImageChops.multiply(mask, ImageChops.invert(cover)), badge)
    mask = mask.resize((n, n), Image.BOX).point(lambda v: 0 if v < 14 else v)       # (a breath of grey beside an edge)
    im = Image.new("RGBA", (n, n), INK[theme] + (0,))
    im.putalpha(mask)
    return im


def png(im):
    b = io.BytesIO()
    im.save(b, "PNG", optimize=True)
    return b.getvalue()


def main():
    folder = pathlib.Path(__file__).resolve().parent.parent / "windows/tip/tsf"
    for letter in ("zh", "en"):
        for private in (False, True):
            for theme in INK:
                pictures = [png(picture(letter, private, theme, n)) for n in SIZES]
                start = 6 + 16 * len(SIZES)
                head = struct.pack("<HHH", 0, 1, len(SIZES))
                for n, p in zip(SIZES, pictures):
                    head += struct.pack("<BBBBHHII", n, n, 0, 0, 1, 32, len(p), start)
                    start += len(p)
                name = f"mode_{letter}{'_private' if private else ''}_{theme}.ico"
                (folder / name).write_bytes(head + b"".join(pictures))


if __name__ == "__main__":
    main()
