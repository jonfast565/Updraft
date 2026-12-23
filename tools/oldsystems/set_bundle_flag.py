#!/usr/bin/env python3
"""set_bundle_flag.py FILE.bin: marks a MacBinary application as having icons (the Finder's "has bundle" flag)."""
import binascii
import sys

with open(sys.argv[1], "r+b") as f:
    header = bytearray(f.read(128))
    header[73] |= 0x20
    header[124:126] = binascii.crc_hqx(bytes(header[:124]), 0).to_bytes(2, "big")
    f.seek(0)
    f.write(header)
