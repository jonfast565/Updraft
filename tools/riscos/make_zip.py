#!/usr/bin/env python3
"""Packs folders into a .zip that RISC OS unpacks with its file types.

  make_zip.py OUT.zip NAME=PATH...     NAME in the archive for a file or folder; a file's type is in its name: "!Run,feb"

RISC OS has no extensions: a file's type is part of its load address, and SparkFS's extra field "ARC0" carries that in a .zip.
A name without a type becomes a text."""
import pathlib
import re
import struct
import sys
import time
import zipfile

TYPE = re.compile(r"^(.+),([0-9a-f]{3})$")
TEXT = 0xFFF
SINCE_1900 = 2208988800   # seconds from 1900, where RISC OS starts to count, to 1970
FOLDER = 0x10


def extra(kind, seconds):
    """The field of SparkFS: load and execution address (type and centiseconds since 1900), and that its owner may read and write it."""
    stamp = int((seconds + SINCE_1900) * 100)
    return struct.pack("<HH4sIIII", 0x4341, 20, b"ARC0", 0xFFF00000 | kind << 8 | stamp >> 32 & 0xFF, stamp & 0xFFFFFFFF, 0x3, 0)


def entry(name, kind, seconds):
    out = zipfile.ZipInfo(name, time.gmtime(seconds)[:6])
    out.compress_type = zipfile.ZIP_DEFLATED
    out.create_system = 13   # Acorn RISC OS
    if kind is None:
        out.external_attr = FOLDER
    else:
        out.extra = extra(kind, seconds)
    return out


def add(archive, name, path):
    seconds = int(path.stat().st_mtime)
    if path.is_dir():
        archive.writestr(entry(name + "/", None, seconds), b"")
        for inner in sorted(path.iterdir()):
            add(archive, f"{name}/{inner.name}", inner)
        return
    typed = TYPE.match(name)
    archive.writestr(entry(typed[1] if typed else name, int(typed[2], 16) if typed else TEXT, seconds), path.read_bytes())


def main(out, *what):
    with zipfile.ZipFile(out, "w") as archive:
        for one in what:
            name, _, path = one.partition("=")
            add(archive, name, pathlib.Path(path))


if __name__ == "__main__":
    if len(sys.argv) < 3 or any("=" not in one for one in sys.argv[2:]):
        sys.exit(__doc__)
    main(*sys.argv[1:])
