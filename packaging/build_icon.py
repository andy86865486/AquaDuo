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
BACK = ((0x93, 0xB3, 0xB8), (0x7C, 0x9F, 0xA5))
SIZES = (16, 20, 24, 32, 40, 48, 64, 256)
W = 2048                                                # drawn at twice 1024, the unit of the numbers below


def key(box, radius):
    m = Image.new("L", (W, W), 0)
    ImageDraw.Draw(m).rounded_rectangle([v * 2 for v in box], radius * 2, fill=255)
    return m


def fill(top, bottom):
    g = Image.new("RGB", (1, W))
    for y in range(W):
        g.putpixel((0, y), tuple(round(a + (b - a) * y / (W - 1)) for a, b in zip(top, bottom)))
    return g.resize((W, W))


def symbol(font):
    f = ImageFont.truetype(font, 740 * 2)
    f.set_variation_by_name("Black")
    m = Image.new("L", (W, W), 0)
    d = ImageDraw.Draw(m)
    x0, y0, x1, y1 = d.textbbox((0, 0), "ㄅ", font=f)
    d.text((437 * 2 - (x0 + x1) / 2, 587 * 2 - (y0 + y1) / 2), "ㄅ", font=f, fill=255)
    return m


def draw(font):
    front = key((20, 170, 854, 1004), 190)
    gap = front.resize((256, 256)).filter(ImageFilter.MaxFilter(13)).resize((W, W), Image.BICUBIC)
    icon = Image.new("RGBA", (W, W), (0, 0, 0, 0))
    for mask, colour in ((ImageChops.subtract(key((300, 20, 1004, 724), 160), gap), fill(*BACK)), (front, fill(*FRONT)),
                         (symbol(font), Image.new("RGB", (W, W), (255, 255, 255)))):
        layer = colour.convert("RGBA")
        layer.putalpha(mask)
        icon.alpha_composite(layer)
    return icon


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
    icon = draw(sys.argv[1] if len(sys.argv) > 1 else "C:/Windows/Fonts/NotoSansTC-VF.ttf")
    pictures = [entry(icon.resize((n, n), Image.LANCZOS)) for n in SIZES]
    at = 6 + 16 * len(SIZES)
    head = struct.pack("<HHH", 0, 1, len(SIZES))
    for n, p in zip(SIZES, pictures):
        head += struct.pack("<BBBBHHII", n % 256, n % 256, 0, 0, 1, 32, len(p), at)
        at += len(p)
    (repo / "windows/tip/tsf/aquaduo.ico").write_bytes(head + b"".join(pictures))
    icon.resize((256, 256), Image.LANCZOS).save(repo / "docs/images/aquaduo.png", optimize=True)


if __name__ == "__main__":
    main()
