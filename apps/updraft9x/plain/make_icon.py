#!/usr/bin/env python3
"""make_icon.py OUT.ico: the picture of a setup program whose application has none, a box with an arrow into it. The packager writes the
application's own over the pictures of 16, 32 and 48 pixels (libs/installers, SetupBrand); the one of 16 colours is for Windows 95."""
import struct
import sys

BOX, LID, ARROW, EDGE = (0xC8, 0x9B, 0x5A), (0xE3, 0xC0, 0x8A), (0x1E, 0x6F, 0xB8), (0x6B, 0x4A, 0x20)


def colour(x, y):   # of a point in a square of 32; None = nothing there
    if 13.5 <= x < 18.5 and 2 <= y < 11 or 11 <= y < 17 and abs(x - 16) < 17 - y:
        return ARROW
    if 3 <= x < 29 and 14 <= y < 30:
        if x < 4 or x >= 28 or y < 15 or y >= 29 or 19 <= y < 20:
            return EDGE
        return LID if y < 19 else BOX
    return None


def pixel(x, y, size, fine=4):
    parts = [colour((x + (i + .5) / fine) * 32 / size, (y + (j + .5) / fine) * 32 / size) for i in range(fine) for j in range(fine)]
    seen = [p for p in parts if p]
    if not seen:
        return 0, 0, 0, 0
    return tuple(sum(p[c] for p in seen) // len(seen) for c in (2, 1, 0)) + (255 * len(seen) // len(parts),)


def mask(size, seen):
    row = (size + 31) // 32 * 4
    out = b""
    for y in reversed(range(size)):
        bits = 0
        for x in range(size):
            bits = bits << 1 | (not seen(x, y))
        out += (bits << (row * 8 - size)).to_bytes(row, "big")
    return out


def full(size):
    pixels = b"".join(bytes(pixel(x, y, size)) for y in reversed(range(size)) for x in range(size))
    return struct.pack("<IiiHHIIiiII", 40, size, size * 2, 1, 32, 0, len(pixels), 0, 0, 0, 0) + pixels + mask(size, lambda x, y: pixel(x, y, size)[3] > 127)


def plain(size=32):
    table = [None, EDGE, BOX, LID, ARROW]
    shades = [(0, 0, 0), (128, 128, 0), (128, 128, 0), (255, 255, 0), (0, 0, 255)] + [(0, 0, 0)] * 11   # as Windows' 16 colours have them
    at = lambda x, y: table.index(colour(x + .5, y + .5))
    rows = b"".join(bytes(at(x, y) << 4 | at(x + 1, y) for x in range(0, size, 2)) for y in reversed(range(size)))
    palette = b"".join(bytes((b, g, r, 0)) for r, g, b in shades)
    return struct.pack("<IiiHHIIiiII", 40, size, size * 2, 1, 4, 0, len(rows), 0, 0, 0, 0) + palette + rows + mask(size, lambda x, y: at(x, y) > 0)


pictures = [(32, 4, plain())] + [(s, 32, full(s)) for s in (16, 32, 48)]
at = 6 + 16 * len(pictures)
head = struct.pack("<HHH", 0, 1, len(pictures))
for size, bits, data in pictures:
    head += struct.pack("<BBBBHHII", size, size, 16 if bits == 4 else 0, 0, 1, bits, len(data), at)
    at += len(data)
with open(sys.argv[1], "wb") as f:
    f.write(head + b"".join(p[2] for p in pictures))
