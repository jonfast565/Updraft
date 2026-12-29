#!/usr/bin/env python3
"""Puts a 32-bit program into the 16-bit one that runs it on Windows 3.1 (apps/updraft9x/win16).

Usage: pack16.py NEAR.EXE FLAT.BIN PROGRAM.EXE OUT.EXE
       pack16.py --beside NAME.EXE NEAR.EXE FLAT.BIN OUT.EXE    it starts that program, which lies in the same folder
"""
import struct
import sys

MARK = b"UPDRAFT16-PARTS\0"


def even(data):
    return data + bytes(-len(data) % 512)


def pack(near, flat, program, beside=b""):
    at = near.find(MARK)
    if at < 0 or near.find(MARK, at + 1) >= 0:
        raise SystemExit("This isn't the 16-bit program: it must have one place for the parts")
    if len(beside) > 12 or bool(beside) == bool(program) or program[:2] not in (b"", b"MZ"):
        raise SystemExit("One program is needed, or the short name of one")
    near, flat = even(near), even(flat)
    parts = struct.pack("<4I16s", len(near), len(flat), 0 if beside else len(near) + len(flat), len(program), beside)
    start = at + len(MARK)
    return near[:start] + parts + near[start + len(parts):] + flat + program


def read(path):
    with open(path, "rb") as file:
        return file.read()


def main(args):
    beside = b""
    if args[:1] == ["--beside"] and len(args) == 5:
        beside, args = args[1].encode("ascii"), args[2:]
    if len(args) != (3 if beside else 4):
        raise SystemExit(__doc__)
    out = pack(read(args[0]), read(args[1]), b"" if beside else read(args[2]), beside)
    with open(args[-1], "wb") as file:
        file.write(out)


if __name__ == "__main__":
    main(sys.argv[1:])
