#!/usr/bin/env python3
"""Puts packages at the end of an installer for old systems, with their check sums (legacy::InstallerBox reads them).

Usage: box.py PROGRAM VERSION OUT PLATFORM=PACKAGE...
"""
import hashlib
import json
import sys

MARK = b"UPDRAFT-BOX-1\n"
TAIL = 4096


def part(platform, data):
    return {"platform": platform, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}


def box(program, version, packages):
    if program.endswith(MARK):
        raise SystemExit("There are packages in this program already")
    parts = [part("", program)] + [part(p, data) for p, data in packages]
    listed = json.dumps({"version": version, "parts": parts}, separators=(",", ":")).encode()
    end = listed + b"%08d" % len(listed) + MARK
    if len(end) > TAIL:
        raise SystemExit("Too many packages")
    return program + b"".join(data for _, data in packages) + end


def read(path):
    with open(path, "rb") as file:
        return file.read()


def main(args):
    if len(args) < 4 or not all("=" in a for a in args[3:]):
        raise SystemExit(__doc__)
    packages = [(p, read(file)) for p, file in (a.split("=", 1) for a in args[3:])]
    with open(args[2], "wb") as out:
        out.write(box(read(args[0]), args[1], packages))


if __name__ == "__main__":
    main(sys.argv[1:])
