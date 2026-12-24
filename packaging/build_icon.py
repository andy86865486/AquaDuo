#!/usr/bin/env python3
"""Draws AquaDuo's icon: two keys, one behind the other (duo), with ㄅ on the one in front.

Writes windows/tip/tsf/aquaduo.ico, the input method's and the settings window's icon, and docs/images/aquaduo.png, the
README's.  Needs Pillow and Noto Sans TC (OFL; Windows 11 has it):

    python packaging/build_icon.py [path to NotoSansTC-VF.ttf]
"""
import io
import pathlib
import struct
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

FRONT = ((0x4A, 0x5F, 0x75), (0x36, 0x47, 0x5A))        # top, bottom
BACK = ((0x97, 0xB3, 0xC1), (0x7F, 0x9E, 0xAE))
SIZES = (16, 20, 24, 32, 40, 48, 64, 256)
W = 2048                                                # drawn at twice 1024, the unit of the numbers below


def key(box, radius):
    m = Image.new("L", (W, W), 0)
    ImageDraw.Draw(m).rounded_rectangle((box[0], box[1], box[2] - 1, box[3] - 1), radius, fill=255)
    return m


def fill(top, bottom):
    g = Image.new("RGB", (1, W))
    for y in range(W):
        g.putpixel((0, y), tuple(round(a + (b - a) * y / (W - 1)) for a, b in zip(top, bottom)))
    return g.resize((W, W))


def symbol(font, box, pixel, snap):
    """ㄅ in the middle of the front key, a little to the left, as its strokes weigh to the right."""
    f = ImageFont.truetype(font, 646 * 2)
    f.set_variation_by_name("Black")
    m = Image.new("L", (W, W), 0)
    d = ImageDraw.Draw(m)
    x0, y0, x1, y1 = d.textbbox((0, 0), "ㄅ", font=f)
    y = (box[1] + box[3] - y0 - y1) / 2
    if snap:                                            # the top of its bar, 0.26 of the way down, on a pixel's edge
        bar = y + y0 + 0.26 * (y1 - y0)
        y += round(bar / pixel) * pixel - bar
    d.text(((box[0] + box[2] - x0 - x1) / 2 - 6, y), "ㄅ", font=f, fill=255)
    return m


def rounded(mask):
    """The mask with its sharp tips rounded off."""
    edge = 200                                          # room for the blur, so that the canvas's edge does not count
    m = Image.new("L", (W + 2 * edge, W + 2 * edge), 0)
    m.paste(mask, (edge, edge))
    m = m.filter(ImageFilter.GaussianBlur(26)).point(lambda v: 255 if v > 127 else 0)
    return ImageChops.darker(mask, m.crop((edge, edge, W + edge, W + edge)))


def draw(font, n):
    """The icon at n pixels, drawn for that size: the keys' edges and the gap between them fall on whole pixels."""
    pixel = W / n
    front, back = ([round(v * n / 1024) * pixel for v in box] for box in ((20, 212, 812, 1004), (290, 20, 1004, 734)))
    gap = max(1, round(28 * n / 1024)) * pixel          # as wide round the corner as along the sides
    hole = key((front[0] - gap, front[1] - gap, front[2] + gap, front[3] + gap), 182 * 2 + gap)
    icon = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    for mask, colour in ((rounded(ImageChops.subtract(key(back, 164 * 2), hole)), fill(*BACK)),
                         (key(front, 182 * 2), fill(*FRONT)),
                         (symbol(font, front, pixel, n <= 48), Image.new("RGB", (W, W), (255, 255, 255)))):
        layer = colour.convert("RGBA")
        layer.putalpha(mask)
        icon.alpha_composite(layer)
    return icon.resize((n, n), Image.BOX)               # LANCZOS leaves a line along the edges


def entry(im):
    """An icon's picture: PNG at 256, as Windows asks, and a bitmap with its mask below that, which every program reads."""
    n = im.width
    if n >= 256:
        b = io.BytesIO()
        im.save(b, "PNG", optimize=True)
        return b.getvalue()
    pixels = im.transpose(Image.FLIP_TOP_BOTTOM).tobytes("raw", "BGRA")
    row = (n + 31) // 32 * 4
    return struct.pack("<IiiHHIIiiII", 40, n, n * 2, 1, 32, 0, len(pixels) + row * n, 0, 0, 0, 0) + pixels + bytes(row * n)


def main():
    repo = pathlib.Path(__file__).resolve().parent.parent
    font = sys.argv[1] if len(sys.argv) > 1 else "C:/Windows/Fonts/NotoSansTC-VF.ttf"
    pictures = [entry(draw(font, n)) for n in SIZES]
    at = 6 + 16 * len(SIZES)
    head = struct.pack("<HHH", 0, 1, len(SIZES))
    for n, p in zip(SIZES, pictures):
        head += struct.pack("<BBBBHHII", n % 256, n % 256, 0, 0, 1, 32, len(p), at)
        at += len(p)
    (repo / "windows/tip/tsf/aquaduo.ico").write_bytes(head + b"".join(pictures))
    draw(font, 256).save(repo / "docs/images/aquaduo.png", optimize=True)


if __name__ == "__main__":
    main()
