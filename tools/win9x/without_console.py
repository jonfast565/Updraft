#!/usr/bin/env python3
"""Copies a Windows console program as one that has no console: Windows 3.1 (Win32s) starts only those.

  without_console.py PROGRAM COPY
"""
import pathlib
import struct
import sys

b = bytearray(pathlib.Path(sys.argv[1]).read_bytes())
pe = struct.unpack_from("<I", b, 0x3C)[0]
at = pe + 24 + 68   # the optional header's Subsystem
if b[pe:pe + 4] != b"PE\0\0" or struct.unpack_from("<H", b, at)[0] != 3:
    sys.exit(f"{sys.argv[1]}: not a console program")
struct.pack_into("<H", b, at, 2)
pathlib.Path(sys.argv[2]).write_bytes(b)
