#!/usr/bin/env python3
"""make_icons.py ICONS16.png ICONS32.png [48.png 128.png] OUT.r | OUT.ico | OUT.icns | OUT,ff9: the brand icon for the old systems.

The PNGs come from `updraft-icongen --png-dir`. OUT.r is a Mac OS 9 icon family (Rez source: black and white, 256 colours and
masks); OUT.ico is a Windows 95 icon in 16 colours, which every display there can show, and 256.
OUT.icns is a Mac OS X icon as 10.0 to 10.4 read it: full colour and an 8-bit mask, no PNG inside.
OUT,ff9 is a sprite file of RISC OS 5 from pictures of 34 and 17 pixels: !updraft and, for small icons, sm!updraft.
"""
import struct
import sys
import zlib

STEPS = (255, 204, 153, 102, 51, 0)
RAMP = (238, 221, 187, 170, 136, 119, 85, 68, 34, 17)
MAC = [(r, g, b) for r in STEPS for g in STEPS for b in STEPS][:-1]   # the Mac's own 256 colours, black last
MAC += [(v, 0, 0) for v in RAMP] + [(0, v, 0) for v in RAMP] + [(0, 0, v) for v in RAMP] + [(v, v, v) for v in RAMP] + [(0, 0, 0)]
VGA = [(0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0), (0, 0, 128), (128, 0, 128), (0, 128, 128), (192, 192, 192),
       (128, 128, 128), (255, 0, 0), (0, 255, 0), (255, 255, 0), (0, 0, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255)]


def nearest(colour, palette):
    # with 16 colours to choose from, a soft blue is closest to grey: a colour stays a colour there
    vivid = len(palette) == 16 and max(colour) - min(colour) > 80
    choice = [i for i, p in enumerate(palette) if not vivid or max(p) != min(p)]
    return min(choice, key=lambda i: sum((a - b) ** 2 for a, b in zip(colour, palette[i])))


def pixels(path):
    """(width, [(r, g, b, a)...]) of a square PNG as Qt writes it: 8 bits, RGBA, not interlaced."""
    with open(path, "rb") as f:
        png = f.read()
    at, packed = 8, b""
    while at < len(png):
        size, kind = struct.unpack(">I4s", png[at:at + 8])
        body = png[at + 8:at + 8 + size]
        if kind == b"IHDR":
            width, height, *form = struct.unpack(">IIBBBBB", body)
        if kind == b"IDAT":
            packed += body
        at += size + 12
    if width != height or form != [8, 6, 0, 0, 0]:
        sys.exit(f"{path}: not a square 8-bit RGBA PNG")
    raw, stride, previous, out = zlib.decompress(packed), width * 4, bytes(width * 4), []
    for y in range(height):
        method, line = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for x in range(stride):
            a, b, c = line[x - 4] if x >= 4 else 0, previous[x], previous[x - 4] if x >= 4 else 0
            paeth = min((abs(b - c), 0, a), (abs(a - c), 1, b), (abs(a + b - 2 * c), 2, c))[2]
            line[x] = (line[x] + (0, a, b, (a + b) // 2, paeth)[method]) & 255
        out += [tuple(line[x:x + 4]) for x in range(0, stride, 4)]
        previous = line
    return width, out


def bits(values):
    return bytes(sum(bit << (7 - i) for i, bit in enumerate(values[at:at + 8])) for at in range(0, len(values), 8))


def data(kind, number, content):
    lines = [content[i:i + 32].hex().upper() for i in range(0, len(content), 32)]
    return f"data '{kind}' ({number}) {{\n" + "".join(f'\t$"{line}"\n' for line in lines) + "};\n"


def rez(sizes):
    out = "/* Made by tools/oldsystems/make_icons.py from the brand icon. */\n"
    for (bw, colour), (width, px) in zip((("ics#", "ics8"), ("ICN#", "icl8")), sizes):
        mask = [int(p[3] >= 128) for p in px]
        dark = [int(p[3] >= 128 and sum(p[:3]) < 480) for p in px]
        out += data(bw, 128, bits(dark) + bits(mask))
        out += data(colour, 128, bytes(nearest(p[:3], MAC) if m else 0 for p, m in zip(px, mask)))
    return out.encode()


def ico_image(width, px, palette, depth):
    header = struct.pack("<IiiHHIIiiII", 40, width, width * 2, 1, depth, 0, 0, 0, 0, len(palette), 0)
    header += b"".join(struct.pack("BBBB", b, g, r, 0) for r, g, b in palette)
    rows = [px[y * width:(y + 1) * width] for y in reversed(range(width))]
    colour = b""
    for row in rows:
        index = [nearest(p[:3], palette) if p[3] >= 128 else palette.index((0, 0, 0)) for p in row]
        line = bytes(index) if depth == 8 else bytes(a << 4 | b for a, b in zip(index[::2], index[1::2]))
        colour += line.ljust((len(line) + 3) // 4 * 4, b"\0")
    mask = b"".join(bits([int(p[3] < 128) for p in row]).ljust(4, b"\0") for row in rows)
    return header + colour + mask


def ico(sizes):
    images = [(w, n, d, ico_image(w, px, p, d)) for w, px in sizes for n, d, p in ((16, 4, VGA), (0, 8, MAC))]
    out, at = struct.pack("<HHH", 0, 1, len(images)), 6 + 16 * len(images)
    for width, colours, depth, body in images:
        out += struct.pack("<BBBBHHII", width, width, colours, 0, 1, depth, len(body), at)
        at += len(body)
    return out + b"".join(body for *_, body in images)


def packed(values):
    """Apple's run-length coding: 128 + n - 3 and a byte for n equal ones, n - 1 and the bytes for n others."""
    out, at, plain = b"", 0, b""
    while at < len(values):
        run = 1
        while run < 130 and at + run < len(values) and values[at + run] == values[at]:
            run += 1
        if run < 3:
            plain += values[at:at + run]
        if plain and (run >= 3 or len(plain) >= 127 or at + run >= len(values)):
            out += bytes([len(plain) - 1]) + plain
            plain = b""
        if run >= 3:
            out += bytes([125 + run, values[at]])
        at += run
    return out


def icns(sizes):
    kinds = {16: (b"is32", b"s8mk"), 32: (b"il32", b"l8mk"), 48: (b"ih32", b"h8mk"), 128: (b"it32", b"t8mk")}
    out = b""
    for width, px in sizes:
        colour, mask = kinds[width]
        body = b"\0" * 4 * (width == 128) + b"".join(packed(bytes(p[i] for p in px)) for i in range(3))
        for kind, content in ((colour, body), (mask, bytes(p[3] for p in px))):
            out += kind + struct.pack(">I", len(content) + 8) + content
    return b"icns" + struct.pack(">I", len(out) + 8) + out


def sprites(sizes):
    out = b""
    for width, px in sizes:
        name = b"!updraft" if width == 34 else b"sm!updraft"
        image = b"".join(struct.pack("<BBBB", r, g, b, 0) for r, g, b, _ in px)
        words = (width + 31) // 32   # of a row of the mask, whose first pixel is the lowest bit
        rows = [px[y * width:(y + 1) * width] for y in range(width)]
        mask = b"".join(sum(1 << x for x, p in enumerate(row) if p[3] >= 128).to_bytes(4 * words, "little") for row in rows)
        mode = 6 << 27 | 90 << 14 | 90 << 1 | 1   # 32 bits a pixel, 90 dots an inch
        out += struct.pack("<I12s7I", 44 + len(image) + len(mask), name, width - 1, width - 1, 0, 31, 44, 44 + len(image), mode) + image + mask
    return struct.pack("<3I", len(sizes), 16, 16 + len(out)) + out


def main():
    *pictures, target = sys.argv[1:]
    make = {".ico": ico, ".icns": icns, ",ff9": sprites}.get(target[max(target.rfind("."), target.rfind(",")):], rez)
    with open(target, "wb") as f:
        f.write(make([pixels(p) for p in pictures]))


if __name__ == "__main__":
    main()
