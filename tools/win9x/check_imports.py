#!/usr/bin/env python3
"""Checks that a program can start on Windows 95: every function it imports must be one Windows 95 has.

  check_imports.py PROGRAM...                          against windows95-imports.txt beside this script
  check_imports.py --dlls DIR [--dlls DIR] PROGRAM...  against real system DLLs (a function must be in every DIR that has the
                                                       DLL), then rewrites windows95-imports.txt with what the programs use

A function that came after NT 3.1 is refused as well, by the list below: there are no DLLs of Windows 3.1 or NT 3.x here to ask.

A missing one stops the program with a message before main() runs, so this is worth checking on every build.
"""
import argparse
import pathlib
import struct
import sys

# From Microsoft's documentation of each: "Windows NT 3.5 or later", "3.51", "4.0", "Windows 95".
AFTER_NT31 = set("""GetSystemTimeAsFileTime GetVersionExA GetShortPathNameA IsDBCSLeadByteEx GetDiskFreeSpaceExA CompareStringA GetProcessHeap HeapReAlloc
  InterlockedCompareExchange InitializeCriticalSectionAndSpinCount TryEnterCriticalSection GetFileAttributesExA GetLongPathNameA GetNumberFormatA IsDebuggerPresent
  SwitchToThread SignalObjectAndWait InitCommonControls InitCommonControlsEx Shell_NotifyIconA SHGetFileInfoA ShellExecuteExA CheckMenuRadioItem
  SetMenuDefaultItem MessageBoxIndirectA GetMenuItemInfoA SetMenuItemInfoA InsertMenuItemA TrackPopupMenuEx RegisterClassExA CreateIconIndirect LoadImageA
  DrawFrameControl DrawEdge GetSysColorBrush SetScrollInfo GetScrollInfo GetMonitorInfoA AnimateWindow SystemParametersInfoForDpi""".split())
LIST = pathlib.Path(__file__).with_name("windows95-imports.txt")


class Pe:
    """Just enough of a 32-bit PE file to read its import and export names."""

    def __init__(self, path):
        self.b = pathlib.Path(path).read_bytes()
        pe = self.u32(0x3C)
        if self.b[:2] != b"MZ" or self.b[pe:pe + 4] != b"PE\0\0" or self.u16(pe + 24) != 0x10B:
            raise ValueError(f"{path}: not a 32-bit Windows program")
        table = pe + 24 + self.u16(pe + 20)
        self.sections = [struct.unpack_from("<IIII", self.b, table + 40 * i + 8) for i in range(self.u16(pe + 6))]
        self.exports_at, self.imports_at = self.u32(pe + 24 + 96), self.u32(pe + 24 + 104)
        self.subsystem = struct.unpack_from("<HH", self.b, pe + 24 + 48)

    def u16(self, at): return struct.unpack_from("<H", self.b, at)[0]
    def u32(self, at): return struct.unpack_from("<I", self.b, at)[0]

    def offset(self, rva):
        for size, start, raw, at in self.sections:
            if start <= rva < start + max(size, raw):
                return rva - start + at
        raise ValueError("an address is outside every section")

    def text(self, rva):
        at = self.offset(rva)
        return self.b[at:self.b.index(b"\0", at)].decode("latin-1")

    def imports(self):
        found, at = set(), self.offset(self.imports_at) if self.imports_at else 0
        while at and self.u32(at + 12):
            dll = self.text(self.u32(at + 12)).upper()
            thunk = self.offset(self.u32(at) or self.u32(at + 16))
            while value := self.u32(thunk):
                found.add((dll, f"#{value & 0xFFFF}" if value >> 31 else self.text(value + 2)))
                thunk += 4
            at += 20
        return found

    def exports(self):
        at = self.offset(self.exports_at)
        names = self.offset(self.u32(at + 32))
        return {self.text(self.u32(names + 4 * i)) for i in range(self.u32(at + 24))}


class RealDlls:
    def __init__(self, folders):
        self.exports = {}
        for folder in folders:
            for f in pathlib.Path(folder).iterdir():
                if f.suffix.lower() == ".dll":
                    self.exports.setdefault(f.name.upper(), []).append(Pe(f).exports())

    def has(self, entry):
        dll, name = entry
        return dll in self.exports and all(name in names for names in self.exports[dll])


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--dlls", action="append", default=[], metavar="DIR")
    parser.add_argument("programs", nargs="+")
    args = parser.parse_args()
    used = {p: Pe(p) for p in args.programs}
    if args.dlls:
        real = RealDlls(args.dlls)
        known = {i for p in used.values() for i in p.imports() if real.has(i)}
    else:
        known = {tuple(line.split()) for line in LIST.read_text().splitlines() if line and not line.startswith("#")}
    bad = [f"{path}: {dll} has no {name}" for path, p in used.items() for dll, name in sorted(p.imports() - known)]
    bad += [f"{path}: {name} came after NT 3.1: look it up while running" for path, p in used.items() for _, name in sorted(p.imports()) if name in AFTER_NT31]
    bad += [f"{path}: needs Windows {p.subsystem[0]}.{p.subsystem[1]}" for path, p in used.items() if p.subsystem > (3, 10)]
    print("\n".join(bad) if bad else f"every import is in Windows 95, and none came after NT 3.1 ({len(known)} functions known)")
    if args.dlls and not bad:
        head = "# Functions updraft9x and its window use, each found in Windows 95's own DLLs (check_imports.py --dlls writes this file).\n"
        LIST.write_text(head + "".join(f"{d} {n}\n" for d, n in sorted(known)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
