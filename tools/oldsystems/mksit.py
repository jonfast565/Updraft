#!/usr/bin/env python3
"""mksit.py OUT.sit THING...   Packs files and folders into a StuffIt archive for the tests: the old layout, nothing compressed.

Types, Finder flags and resource forks are kept. --demo writes the archive DropStuff made (tests/legacy/SitSamples.h) instead."""
import base64, os, re, struct, sys
from ctypes import CDLL, c_char_p, create_string_buffer

LIBC = CDLL(None, use_errno=True)

def crc(data):   # CRC-16/ARC
    c = 0
    for b in data:
        c ^= b
        for _ in range(8): c = c >> 1 ^ 0xa001 if c & 1 else c >> 1
    return c

def finder_info(path):
    info = create_string_buffer(32)
    return info.raw if LIBC.getxattr(c_char_p(os.fsencode(path)), b"com.apple.FinderInfo", info, 32, 0, 1) == 32 else bytes(32)

def header(kind, name, info=bytes(32), resources=b"", data=b""):
    sizes = struct.pack(">4I", len(resources), len(data), len(resources), len(data))
    h = bytes([kind, kind, len(name)]) + name.ljust(63, b"\0") + info[:10] + struct.pack(">2I", 3000000000, 3000000000) + sizes
    h += struct.pack(">2H", crc(resources), crc(data)) + bytes(6)
    return h + struct.pack(">H", crc(h))

def pack(path):
    name = os.path.basename(path).encode("mac_roman")
    if os.path.isdir(path):
        inside = b"".join(pack(os.path.join(path, n)) for n in sorted(os.listdir(path)))
        return header(32, name, finder_info(path)) + inside + header(33, b"")
    data = open(path, "rb").read()
    try: resources = open(path + "/..namedfork/rsrc", "rb").read()
    except OSError: resources = b""
    return header(0, name, finder_info(path), resources, data) + resources + data

def main(out, *things):
    if things == ("--demo",):
        text = open(os.path.join(os.path.dirname(__file__), "../../tests/legacy/SitSamples.h")).read()
        whole = base64.b64decode("".join(re.findall(r'"([^"]*)"', text[text.index("kDemo ="):].split(";", 1)[0])), validate=True)
    else:
        body = b"".join(pack(t.rstrip("/")) for t in things)
        whole = b"SIT!" + struct.pack(">HI", len(things), 22 + len(body)) + b"rLau\1" + bytes(7) + body
    open(out, "wb").write(whole)

if __name__ == "__main__":
    if len(sys.argv) < 3: sys.exit(__doc__)
    main(*sys.argv[1:])
