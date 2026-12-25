#!/usr/bin/env python3
"""Tests tools/win9x/make_ne.py without a cross compiler, and looks at a program it made.

  make_ne_test.py               the test: makes an object by hand, and reads the program back as Windows' loader does
  make_ne_test.py updinput.exe  only reads that one
"""
import pathlib
import struct
import subprocess
import sys
import tempfile

TOOL = pathlib.Path(__file__).resolve().parents[2] / "tools/win9x/make_ne.py"


class Ne:
    """A program as the loader of Windows 3.1 sees it (Microsoft's description of the format)."""

    def __init__(self, b):
        self.b = b
        assert b[:2] == b"MZ" and self.u16(0x18) == 0x40, "a DOS program that says where the Windows one is"
        self.at = at = struct.unpack_from("<I", b, 0x3C)[0]
        assert at % 16 == 0 and b[at:at + 2] == b"NE"
        assert self.u16(at + 0x0C) == 0x0302, "each start has data of its own; it is for Windows' windows"
        assert b[at + 0x36] == 2 and self.u16(at + 0x3E) == 0x030A, "for Windows 3.1"
        self.ip, self.cs, self.sp, self.ss = struct.unpack_from("<4H", b, at + 0x14)
        self.heap, self.stack = self.u16(at + 0x10), self.u16(at + 0x12)
        shift = self.u16(at + 0x32)
        self.segments = []
        for i in range(self.u16(at + 0x1C)):
            sector, size, flags, room = struct.unpack_from("<4H", b, at + self.u16(at + 0x22) + 8 * i)
            assert (sector << shift) + size <= len(b) and room >= size
            self.segments.append((sector << shift, size, flags))
        self.data = self.u16(at + 0x0E)
        self.name = self.text(at + self.u16(at + 0x26))
        self.modules = [self.text(at + self.u16(at + 0x2A) + self.u16(at + self.u16(at + 0x28) + 2 * i)) for i in range(self.u16(at + 0x1E))]
        entries = at + self.u16(at + 0x04)
        assert b[entries:entries + self.u16(at + 0x06)] == b"\0\0", "it exports nothing"

    def u16(self, at): return struct.unpack_from("<H", self.b, at)[0]
    def text(self, at): return self.b[at + 1:at + 1 + self.b[at]].decode()
    def segment(self, i): return self.b[self.segments[i][0]:sum(self.segments[i][:2])]

    def calls(self):
        """Every far call of the code: where, module, number. Each place is a chain of one."""
        at, size, flags = self.segments[0]
        assert flags & 0x100 and not flags & 1
        at += size
        out = []
        for i in range(self.u16(at)):
            source, kind, where, module, number = struct.unpack_from("<BBHHH", self.b, at + 2 + 8 * i)
            assert (source, kind) == (3, 1), "a whole address, by number"
            assert where + 4 <= size and self.segment(0)[where - 1:where + 4] == b"\x9a\xff\xff\0\0"
            out.append((where, self.modules[module - 1], number))
        assert len({w for w, _, _ in out}) == len(out)
        return out


def fixup(at, number, module): return struct.pack("<HH8s", at, number, module)


def coff(sections, relocations=0):
    at = 20 + 40 * len(sections)
    head, body = struct.pack("<HHIIIHH", 0x14C, len(sections), 0, 0, 0, 0, 0), b""
    for name, data in sections:
        head += struct.pack("<8sIIIIIIHHI", name, 0, 0, len(data), at + len(body), 0, 0, relocations, 0, 0)
        body += data
    return head + body


def make(folder, obj):
    source, to = folder / "t.o", folder / "helper.exe"
    source.write_bytes(obj)
    to.unlink(missing_ok=True)
    run = subprocess.run([sys.executable, str(TOOL), str(source), str(to)], capture_output=True, text=True)
    return (to.read_bytes() if to.exists() else None), run.returncode, run.stderr


def test(folder):
    call = b"\x9a\xff\xff\0\0"
    code = call + b"\x90" + call + b"\xb8\0\x4c\xcd\x21" + call
    data = bytes(16) + b"hello\0" + bytes(500)
    fixups = fixup(1, 91, b"KERNEL") + fixup(7, 299, b"USER") + fixup(17, 289, b"USER") + bytes(12)
    good = [(b".text", code), (b".data", data), (b".fixups", fixups)]
    made, status, why = make(folder, coff(good))
    assert status == 0 and made, why
    p = Ne(made)
    assert p.name == "HELPER" and p.modules == ["KERNEL", "USER"]
    assert (p.cs, p.ip, p.ss, p.sp, p.data) == (1, 0, 2, 0, 2) and p.stack >= 4096 and p.heap > 0
    assert p.segment(0) == code and p.segment(1) == data and p.segments[1][2] & 1
    assert p.calls() == [(1, "KERNEL", 91), (7, "USER", 299), (17, "USER", 289)]

    for what, bad in {
        "needs a linker": coff(good, relocations=1),
        "no far call": coff(good[:2] + [(b".fixups", fixup(2, 91, b"KERNEL"))]),
        ".data": coff([good[0], good[2]]),
        "not an i386 object": b"\x64\x86" + coff(good)[2:],
        "is cut off": coff(good)[:-20],
    }.items():
        made, status, why = make(folder, bad)
        assert status != 0 and made is None and what in why, (what, why)


if __name__ == "__main__":
    if len(sys.argv) > 1:
        numbers = {(m, n) for _, m, n in Ne(pathlib.Path(sys.argv[1]).read_bytes()).calls()}
        assert {("KERNEL", 91), ("USER", 289), ("USER", 299)} <= numbers, numbers
        print("a 16-bit program, and every call in it has its place")
    else:
        with tempfile.TemporaryDirectory() as t:
            test(pathlib.Path(t))
