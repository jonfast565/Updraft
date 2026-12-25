#!/usr/bin/env python3
"""Makes a 16-bit Windows program (NE) of an object file: no linker here writes them any more.

  make_ne.py OBJECT PROGRAM

.text and .data of the object (i386 COFF) become the code and the data segment, and the program starts at the first byte of the
code. .fixups has 12 bytes for each far call into Windows: where in the code its address is, the function's number, and the module's name.
Anything the object leaves for a linker to do is an error. Needs Windows 3.1.
"""
import pathlib
import struct
import sys

STACK, HEAP = 4096, 256
SHIFT = 4                      # segments start at multiples of 16 bytes
PRELOAD, DATA, RELOCATED = 0x40, 0x01, 0x100
STUB = bytes.fromhex("0e1fba0e00b409cd21b8014ccd21") + b"This program needs Windows 3.1.\r\n$"


class Object:
    def __init__(self, b):
        machine, count, _, _, _, optional, _ = struct.unpack_from("<HHIIIHH", b, 0)
        if machine != 0x14C:
            raise ValueError("not an i386 object")
        self.sections = {}
        for i in range(count):
            name, _, _, size, at, _, _, relocations, _, _ = struct.unpack_from("<8sIIIIIIHHI", b, 20 + optional + 40 * i)
            name = name.rstrip(b"\0").decode()
            if relocations:
                raise ValueError(f"{name} needs a linker")
            if at + size > len(b):
                raise ValueError(f"{name} is cut off")
            self.sections[name] = b[at:at + size] if at else bytes(size)

    def imports(self):
        code, raw = self.sections[".text"], self.sections[".fixups"]
        raw = raw[:len(raw) // 12 * 12]
        out = []
        for at in range(0, len(raw), 12):
            site, ordinal, module = struct.unpack_from("<HH8s", raw, at)
            if not ordinal and not module.strip(b"\0"):
                continue               # the assembler fills the section up
            if code[site - 1:site + 4] != b"\x9a\xff\xff\0\0":
                raise ValueError(f"no far call at {site:#x}")
            out.append((site, module.rstrip(b"\0").decode(), ordinal))
        return out


def text(s):
    return bytes([len(s)]) + s.encode()


def program(name, code, data, imports):
    modules = sorted({m for _, m, _ in imports})
    names, places = b"\0", []
    for m in modules:
        places.append(len(names))
        names += text(m)
    # 3: a whole far address; 1: by number
    fixups = struct.pack("<H", len(imports)) + b"".join(struct.pack("<BBHHH", 3, 1, at, modules.index(m) + 1, n) for at, m, n in imports)

    mz = bytearray(64) + STUB
    mz += bytes(-len(mz) % 16)
    struct.pack_into("<14H", mz, 0, 0x5A4D, len(mz) % 512, (len(mz) + 511) // 512, 0, 4, 0, 0xFFFF, 0, 0x100, 0, 0, 0, 0x40, 0)
    struct.pack_into("<I", mz, 0x3C, len(mz))

    segments = 0x40
    resident = segments + 2 * 8    # there is no resource table: it would begin here, too
    resident_names = text(name) + b"\0\0" + b"\0"
    references = resident + len(resident_names)
    imported = references + 2 * len(modules)
    entries = imported + len(names)
    other_names = entries + 2
    head = other_names + 1
    align = lambda n: -(-n >> SHIFT) << SHIFT
    code_at = align(len(mz) + head)
    data_at = align(code_at + len(code) + len(fixups))

    ne = struct.pack("<2sBBHHIHHHHHHHHHHHHHHHHIHHHBBHHHH", b"NE", 5, 0, entries, 2, 0,
                     0x0302,                       # each start has its own data; made for Windows' windows
                     2, HEAP, STACK, 0, 1, 0, 2,   # data is segment 2; starts at 1:0, the stack behind the data
                     2, len(modules), 1, segments, resident, resident, references, imported, len(mz) + other_names, 0, SHIFT, 0, 2, 0, 0, 0, 0, 0x030A)
    table = struct.pack("<4H", code_at >> SHIFT, len(code), PRELOAD | RELOCATED, len(code)) + struct.pack("<4H", data_at >> SHIFT, len(data), PRELOAD | DATA, len(data))
    out = bytes(mz) + ne + table + resident_names + b"".join(struct.pack("<H", p) for p in places) + names + b"\0\0" + b"\0"
    assert len(ne) == 0x40 and len(out) == len(mz) + head
    out = out.ljust(code_at, b"\0") + code + fixups
    return out.ljust(data_at, b"\0") + data


def main():
    source, to = map(pathlib.Path, sys.argv[1:3])
    try:
        o = Object(source.read_bytes())
        to.write_bytes(program(to.stem.upper()[:8], o.sections[".text"], o.sections[".data"], o.imports()))
    except (ValueError, KeyError, struct.error) as e:
        sys.exit(f"{source}: {e}")


if __name__ == "__main__":
    main()
