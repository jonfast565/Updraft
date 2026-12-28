#!/usr/bin/env python3
"""Draws side.bmp, the picture beside the pages of SETUP.EXE, in Windows' sixteen colours: side.py OUT.bmp [HEIGHT]
side31.bmp, for Windows 3.1 with its larger letters, is 256 high.

A floor seen from above at an angle: x goes to the right and down, y to the left and down, and z is up.
Things are drawn from the back to the front."""
import struct
import sys

W, H = 78, int(sys.argv[2]) if len(sys.argv) > 2 else 198
SIZE = .72  # of everything on the floor, in dots
FAR_X, FAR_Y = 33, 42  # where x and y are 0 in the picture
PALETTE = [(0, 0, 0), (128, 0, 0), (0, 128, 0), (128, 128, 0), (0, 0, 128), (128, 0, 128), (0, 128, 128), (192, 192, 192),
           (128, 128, 128), (255, 0, 0), (0, 255, 0), (255, 255, 0), (0, 0, 255), (255, 0, 255), (0, 255, 255), (255, 255, 255)]
BLACK, GREEN, NAVY, TEAL, SILVER, GRAY, YELLOW, BLUE, CYAN, WHITE = 0, 2, 4, 6, 7, 8, 11, 12, 14, 15
picture = [[TEAL] * W for _ in range(H)]


def dot(x, y, color):
    if color is not None and 0 <= x < W and 0 <= y < H:
        picture[y][x] = color


def at(x, y, z):
    return round(FAR_X + (x - y) * SIZE), round(FAR_Y + ((x + y) / 2 - z) * SIZE)


def line(a, b, color):
    (x1, y1), (x2, y2) = at(*a), at(*b)
    steps = max(abs(x2 - x1), abs(y2 - y1), 1)
    for n in range(steps + 1):
        dot(round(x1 + (x2 - x1) * n / steps), round(y1 + (y2 - y1) * n / steps), color)


def mixed(a, b):
    return lambda i, j: a if (i + j) % 2 else b


def dots():
    return ((i, j, (i - FAR_X) / SIZE, (j - FAR_Y) / SIZE) for j in range(H) for i in range(W))


def on_floor(i, j, z=0):
    a, b = (i - FAR_X) / SIZE, 2 * ((j - FAR_Y) / SIZE + z)
    return (a + b) / 2, (b - a) / 2


def floor():
    """It has no end: the picture shows a part of it. Few lines and no pattern, so that the things stand out."""
    for i, j, _, _ in dots():
        x, y = on_floor(i, j)
        if x % 48 < 1 / SIZE or y % 48 < 1 / SIZE:
            dot(i, j, GRAY)


def shadow(x, y, w, d, long):
    """Light comes from the left, so it falls to the right along the floor."""
    for i, j, _, _ in dots():
        fx, fy = on_floor(i, j)
        if any(x + s <= fx < x + w + s and y - s / 3 <= fy < y + d - s / 3 for s in range(long + 1)) and (i + j) % 2:
            dot(i, j, BLACK)


def block(x, y, z, w, d, h, top, front, side):
    """What lies on each face is a colour, or says the colour of a place on it: along the edge, and up (or back)."""
    def color(face, u, v, i, j):
        found = face(u, v) if callable(face) and face.__code__.co_varnames[:1] == ("u",) else face
        return found(i, j) if callable(found) else found

    for i, j, a, b in dots():
        u, v = on_floor(i, j, z + h)
        if x <= u < x + w and y <= v < y + d:
            dot(i, j, color(top, u - x, v - y, i, j))
        u, up = a + y + d, (a + 2 * (y + d)) / 2 - b - z
        if x <= u < x + w and 0 <= up < h:
            dot(i, j, color(front, u - x, up, i, j))
        v, up = x + w - a, (2 * (x + w) - a) / 2 - b - z
        if y <= v < y + d and 0 <= up < h:
            dot(i, j, color(side, y + d - v, up, i, j))
    x2, y2, z2 = x + w, y + d, z + h
    around = [(x, y, z2), (x2, y, z2), (x2, y, z), (x2, y2, z), (x, y2, z), (x, y2, z2), (x, y, z2)]
    for one, other in zip(around, around[1:]):
        line(one, other, BLACK)
    if h > 4:
        line((x + 1, y2, z2), (x2, y2, z2), WHITE)
        line((x2, y2, z2), (x2, y + 1, z2), WHITE)
        line((x2, y2, z2 - 1), (x2, y2, z + 1), WHITE)


def arrow(u, v, middle, foot, size):
    """Updraft's mark on a face: an arrow over a wave."""
    across, up = abs(u - middle), v - foot
    head = size * .5 <= up <= size and across <= (size - up) * 1.1
    stem = size * .15 < up < size * .55 and across <= size * .17
    wave = across < size * .6 and -2.8 < up + (int(u) // 4) % 2 * 1.4 <= -1.2
    return head or stem or wave


def computer():
    def case(u, v):
        if 24 <= u < 39 and 6 <= v < 9:
            return BLACK
        if 28 <= u < 34 and 5 <= v < 6:
            return GRAY
        if 24 <= u < 26 and 2 <= v < 4:
            return GREEN
        return GRAY if 4 <= u < 18 and 2 <= v < 9 and int(v) % 2 == 0 else SILVER

    def screen(u, v):
        if not (3 <= u < 33 and 6 <= v < 29):
            return GREEN if 28 <= u < 31 and 2 <= v < 4 else SILVER
        if not (5 <= u < 31 and 8 <= v < 27):
            return BLACK
        if arrow(u, v, 18, 12, 15):
            return WHITE
        return BLUE if v > 20 else mixed(BLUE, NAVY) if v > 13 else NAVY

    def vents(u, v):
        return BLACK if 8 <= u < 24 and 18 <= v < 27 and int(v) % 3 == 0 else GRAY

    shadow(5, 5, 44, 34, 16)
    block(5, 5, 0, 44, 34, 11, SILVER, case, GRAY)
    block(14, 10, 11, 20, 18, 3, GRAY, GRAY, BLACK)
    block(8, 5, 14, 36, 30, 32, mixed(WHITE, SILVER), screen, vents)


def keyboard(down):
    def keys(u, v):
        return WHITE if u % 5.6 >= 1.4 and v % 4.2 >= 1.4 and 1 < u < 39 and 1 < v < 13 else GRAY

    shadow(33 + down, 55 + down, 40, 14, 3)
    block(33 + down, 55 + down, 0, 40, 14, 3, keys, SILVER, GRAY)


def package(down):
    def front(u, v):
        if 4 <= v < 10:
            return YELLOW
        return WHITE if arrow(u, v, 14, 15, 21) else BLUE

    shadow(130 + down, 108 + down, 28, 12, 12)
    block(130 + down, 108 + down, 0, 28, 12, 40, YELLOW, front, lambda u, v: YELLOW if 4 <= v < 10 else NAVY)


def disk(x, y, z, color, stripe):
    def face(u, v):
        if v < 8 and 6 <= u < 19:
            return BLACK if 14 <= u < 17 and 1 <= v < 6 else SILVER
        if v >= 12 and 4 <= u < 21:
            return stripe if v < 15 else GRAY if 17 <= v < 18.4 and 6 <= u < 19 else WHITE
        return color

    shadow(x, y, 25, 25, 3)
    block(x, y, z, 25, 25, 2, face, color, BLACK)


def write(path):
    rows = b""
    for row in reversed(picture):
        packed = bytes(row[i] << 4 | row[i + 1] for i in range(0, W, 2))
        rows += packed + b"\0" * (-len(packed) % 4)
    start = 14 + 40 + 64
    with open(path, "wb") as out:
        out.write(b"BM" + struct.pack("<IHHI", start + len(rows), 0, 0, start))
        out.write(struct.pack("<IiiHHIIiiII", 40, W, H, 1, 4, 0, len(rows), 0, 0, 16, 16))
        out.write(b"".join(struct.pack("BBBB", b, g, r, 0) for r, g, b in PALETTE) + rows)


def lower(share):
    """What a taller picture has more of goes between the things."""
    return round((H - 198) * share / SIZE)


floor()
computer()
keyboard(lower(.2))
package(lower(.45))
disk(130 + lower(.75), 142 + lower(.75), 0, NAVY, YELLOW)
disk(182 + lower(.95), 159 + lower(.95), 0, BLACK, CYAN)
write(sys.argv[1])
