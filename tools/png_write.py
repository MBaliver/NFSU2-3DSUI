#!/usr/bin/env python3
"""Writes 8-bit PNG files with Python's own zlib, for tex3ds and the picture dumps."""
import struct
import zlib


def write_png(path, w, h, pixels):
    """Write `pixels` (top row first, RGBA or RGB bytes) as a w x h PNG."""
    pixels = bytes(pixels)
    n = len(pixels) // (w * h)
    if n not in (3, 4) or len(pixels) != w * h * n:
        raise ValueError("%d bytes is not a %dx%d RGB or RGBA picture" % (len(pixels), w, h))
    row = w * n
    raw = b"".join(b"\0" + pixels[y * row:(y + 1) * row] for y in range(h))

    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data +
                struct.pack(">I", zlib.crc32(kind + data)))
    with open(path, "wb") as fh:
        fh.write(b"\x89PNG\r\n\x1a\n" +
                 chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6 if n == 4 else 2, 0, 0, 0)) +
                 chunk(b"IDAT", zlib.compress(raw, 6)) + chunk(b"IEND", b""))
