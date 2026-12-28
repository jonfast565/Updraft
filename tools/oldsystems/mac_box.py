#!/usr/bin/env python3
"""Puts the client's package into Updraft Installer for System 6 to Mac OS 9 (box.py), and names the file as people see it.

Usage: mac_box.py UpdraftInstaller.bin VERSION OUT.bin PLATFORM=PACKAGE

It is a MacBinary file. The packages go to the end of the data fork: a 68K program has nothing else there, a PowerPC one has its code
before them, and its 'cfrg' resource then says how long that is.
"""
import binascii
import struct
import sys

import box

NAME = b"Updraft Installer"
HEADER = 128


def padded(data):
    return data + b"\0" * (-len(data) % HEADER)


def resource(fork, kind):
    """Where the data of the first resource of that type is in the fork, or None."""
    data, table = struct.unpack_from(">II", fork, 0)
    types = table + struct.unpack_from(">H", fork, table + 24)[0]
    for i in range(struct.unpack_from(">H", fork, types)[0] + 1):
        name, _, first = struct.unpack_from(">4sHH", fork, types + 2 + i * 8)
        if name == kind:
            return data + (struct.unpack_from(">I", fork, types + first + 4)[0] & 0xFFFFFF) + 4
    return None


def with_length(fork, length):
    """The fragment's length instead of "to the end of the file"."""
    at = resource(fork, b"cfrg")
    if at is None:
        return fork
    where = at + 32 + 24   # the table's head, and what comes before the offset in its first entry
    if struct.unpack_from(">II", fork, where) != (0, 0):
        raise SystemExit("The program's 'cfrg' is not as installer.r has it")
    return fork[:where + 4] + struct.pack(">I", length) + fork[where + 8:]


def main(args):
    if len(args) != 4 or "=" not in args[3]:
        raise SystemExit(__doc__)
    whole = box.read(args[0])
    header = bytearray(whole[:HEADER])
    size, other = struct.unpack_from(">II", header, 83)
    program = whole[HEADER:HEADER + size]
    start = HEADER + len(padded(program))
    fork = with_length(whole[start:start + other], size)
    platform, package = args[3].split("=", 1)
    data = box.box(program, args[1], [(platform, box.read(package))])
    header[1:65] = bytes([len(NAME)]) + NAME.ljust(63, b"\0")
    struct.pack_into(">I", header, 83, len(data))
    header[124:126] = binascii.crc_hqx(bytes(header[:124]), 0).to_bytes(2, "big")
    with open(args[2], "wb") as out:
        out.write(bytes(header) + padded(data) + padded(fork))


if __name__ == "__main__":
    main(sys.argv[1:])
