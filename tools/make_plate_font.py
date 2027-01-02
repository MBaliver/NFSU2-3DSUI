"""Bake the licence plate's letters into 3DS Files/source/platefont.h.

plate.c draws a car's own plate text over the game's plate picture. The letters
come from the UI font (see make_ui_font.py), which is close to the lettering
on the game's plate, thickened a little and sized to the same cap height.

Each glyph is PLATE_GLYPH_H rows of 4-bit coverage, two pixels to a byte, low
nibble first.

Usage (from the repo root):  python tools/make_plate_font.py
"""
import os

from PIL import Image, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TTF = os.path.join(ROOT, "Helvetica67-CondensedMedium MediumItalic.ttf")
OUT = os.path.join(ROOT, "3DS Files", "source", "platefont.h")

CHARS = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-.'!?&"
# The keyboard's other symbols. Some reach under the line, so these are moved up, or
# flattened, to stay in the letters' rows.
SYMBOLS = "\"#$%()*+,/:;<=>@[\\]^_`{|}~"
CAP = 25        # cap height on the 128x64 plate
OVER = 8        # drawn this much larger, then scaled down
BOLD = 0.45     # added to every side of a stroke, in plate pixels


def main():
    size = 10
    while True:
        f = ImageFont.truetype(TTF, size)
        x0, y0, x1, y1 = f.getbbox("H")
        if y1 - y0 >= (CAP - 2 * BOLD) * OVER:
            break
        size += 1
    top = y0
    pad = 2
    height = CAP + 2 * pad
    glyphs = []
    for c in CHARS + SYMBOLS:
        bx0, by0, bx1, by1 = f.getbbox(c)
        w = (bx1 - bx0) // OVER + 1 + 2 * pad
        tall = height * OVER
        drop = 0
        if c in SYMBOLS:
            tall = max(tall, by1 - by0 + 2 * pad * OVER)
            drop = max(0, by1 - top - (tall - 2 * pad * OVER))
        im = Image.new("L", (w * OVER, tall), 0)
        d = ImageDraw.Draw(im)
        b = int(round(BOLD * OVER))
        d.text((pad * OVER - bx0, pad * OVER + b - top - drop), c, font=f, fill=255,
               stroke_width=b, stroke_fill=255)
        im = im.resize((w, height), Image.BOX)
        # Trim the empty columns, so the spacing is plate.c's alone.
        box = im.point(lambda v: 255 if v > 24 else 0).getbbox()
        im = im.crop((box[0], 0, box[2], height))
        glyphs.append((c, im))

    data, offs = [], []
    for c, im in glyphs:
        offs.append(len(data))
        px = [min(15, (v * 15 + 127) // 255) for v in im.tobytes()]
        w = im.width
        for y in range(height):
            row = px[y * w:(y + 1) * w] + [0]
            for x in range(0, (w + 1) // 2 * 2, 2):
                data.append(row[x] | (row[x + 1] if x + 1 < w else 0) << 4)

    with open(OUT, "w", newline="\n") as o:
        o.write("// The licence plate's letters. Made by tools/make_plate_font.py; do not edit.\n")
        o.write("#pragma once\n\n")
        o.write("#define PLATE_GLYPH_H %d\n" % height)
        o.write("#define PLATE_GLYPH_PAD %d   // empty rows above the capitals\n\n" % pad)
        o.write("static const char kPlateChars[] = \"%s\";\n" %
                (CHARS + SYMBOLS).replace("\\", "\\\\").replace('"', '\\"'))
        o.write("static const unsigned char kPlateGlyphW[] = {\n\t%s\n};\n" %
                ", ".join(str(im.width) for _, im in glyphs))
        o.write("static const unsigned short kPlateGlyphAt[] = {\n")
        for i in range(0, len(offs), 14):
            o.write("\t%s,\n" % ", ".join(str(v) for v in offs[i:i + 14]))
        o.write("};\nstatic const unsigned char kPlateGlyphs[%d] = {\n" % len(data))
        for i in range(0, len(data), 20):
            o.write("\t%s,\n" % ",".join("0x%02x" % v for v in data[i:i + 20]))
        o.write("};\n")
    print("%d glyphs, %d bytes, font size %d" % (len(glyphs), len(data), size))


if __name__ == "__main__":
    main()
