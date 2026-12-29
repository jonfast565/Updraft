#!/usr/bin/env python3
"""tools/release/check.py stops a release that isn't complete, holds a part of Qt that may not be passed on, or has a program for another processor."""
import importlib.util
import os
import pathlib
import subprocess
import sys
import tempfile
import zipfile

CHECK = pathlib.Path(__file__).resolve().parents[1] / "tools/release/check.py"
COMMIT = "0" * 40


def program(machine):   # the head of a Windows program
    return b"MZ" + bytes(58) + (64).to_bytes(4, "little") + b"PE\0\0" + machine.to_bytes(2, "little") + bytes(20_000)


def arm64ec(marked):   # a program whose header says x64; marked: its load configuration says that the code is for ARM64
    data = bytearray(program(0x8664))
    data[64 + 6:64 + 8] = (1).to_bytes(2, "little")             # one section
    data[64 + 20:64 + 22] = (240).to_bytes(2, "little")
    data[64 + 24 + 112 + 80:64 + 24 + 112 + 84] = (0x1000).to_bytes(4, "little")
    for i, n in enumerate((0x400, 0x1000, 0x400, 0x800)):       # its size, its place in memory, the same in the file
        data[64 + 24 + 240 + 8 + 4 * i:64 + 24 + 240 + 12 + 4 * i] = n.to_bytes(4, "little")
    data[0x800:0x804] = (0x140).to_bytes(4, "little")
    data[0x8C8:0x8D0] = (0x180001000 if marked else 0).to_bytes(8, "little")
    return bytes(data)


def run(change=None, arch="x64", machine=0x8664, root=""):   # makes the files of Windows without the packages, for which zstd would be needed
    with tempfile.TemporaryDirectory() as folder:
        at = pathlib.Path(folder) / f"windows-{arch}"
        at.mkdir()
        (at / "commit").write_text(COMMIT)
        for n in ("Updraft", "UpdraftFleetServer"):
            (at / f"{n}-1.2.3-windows-{arch}.msi").write_bytes(b"\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1" + b"x" * 4096)
        files = {"updraftd.exe": program(machine), "Qt6Core.dll": program(machine), "licences/THIRD-PARTY.txt": b"text"}
        if change:
            change(at, files)
        with zipfile.ZipFile(at / f"updraft-agent-1.2.3-windows-{arch}.zip", "w") as z:
            for name, data in files.items():
                z.writestr(name, data)
        done = subprocess.run([sys.executable, str(CHECK), folder, "1.2.3", COMMIT, f"windows-{arch}"], capture_output=True, text=True,
                              env=os.environ | {"UPDRAFT_HOME_ROOT": root})
        return done.stdout + done.stderr


def program16(windows):   # the head of a 16-bit Windows program, and the Windows it asks for
    head = bytearray(b"NE" + bytes(0x3E))
    head[0x36] = 2
    head[0x3E:0x40] = windows.to_bytes(2, "little")
    return b"MZ" + bytes(58) + (64).to_bytes(4, "little") + bytes(head) + bytes(20_000)


def old_systems(installer):   # the installer for Windows 3.1 alone, with nothing packed into it
    with tempfile.TemporaryDirectory() as folder:
        at = pathlib.Path(folder) / "old-systems"
        at.mkdir()
        (at / "commit").write_text(COMMIT)
        (at / "Updraft-Setup-1.2.3-windows-3.1.exe").write_bytes(installer)
        done = subprocess.run([sys.executable, str(CHECK), folder, "1.2.3", COMMIT, "old-systems"], capture_output=True, text=True)
        return done.stdout + done.stderr


def expect(said, *wanted, never=()):
    for w in wanted:
        assert w in said, f"{w!r} is not in:\n{said}"
    for n in never:
        assert n not in said, f"{n!r} is in:\n{said}"


expect(run(), "updraft-1.2.3-windows-x64.upkg is missing", never=("Qt6Core", "processor", "is no program", "licences"))
expect(run(lambda at, f: f.update({"Qt6HttpServer.dll": program(0x8664)})), "QtHttpServer is a part of Qt")
expect(run(lambda at, f: f.update({"platforminputcontexts/qtvirtualkeyboardplugin.dll": program(0x8664)})), "qtvirtualkeyboardplugin.dll is a part of Qt")
expect(run(lambda at, f: f.pop("licences/THIRD-PARTY.txt")), "has no licences of others")
expect(run(lambda at, f: f.update({"updraftd.exe": program(0xAA64)})), "updraftd.exe: is no program for windows-x64")
expect(run(lambda at, f: (at / "commit").write_text("1" * 40)), "built from another commit")
expect(run(lambda at, f: (at / "Updraft-1.2.2-windows-x64.msi").write_bytes(b"x")), "Updraft-1.2.2-windows-x64.msi is no part of a release")
expect(run(lambda at, f: f.update({"vcruntime140_1.dll": arm64ec(True)}), "arm64", 0xAA64), "is missing", never=("is no program",))
expect(run(lambda at, f: f.update({"vcruntime140_1.dll": arm64ec(False)}), "arm64", 0xAA64), "vcruntime140_1.dll: is no program for windows-arm64")
expect(run(root="MIIB"), "updraft-agent-1.2.3-windows-x64.zip: doesn't have the root certificate")
expect(run(lambda at, f: f.update({"model.dll": program(0x8664) + b"MIIB"}), root="MIIB"), "is missing", never=("root certificate",))
expect(old_systems(program16(0x30A)), "is missing", never=("windows-3.1.exe: is no",))
expect(old_systems(program16(0x400)), "windows-3.1.exe: is no 16-bit program for Windows 3.1")
expect(old_systems(program(0x14C)), "windows-3.1.exe: is no 16-bit program for Windows 3.1")
# the help of a program with a window, which would otherwise be missed by nobody
spec = importlib.util.spec_from_file_location("check", CHECK)
module = importlib.util.module_from_spec(spec)
spec.loader.exec_module(module)
for platform, name, book in (("windows-x64", "updraft-1.2.3-windows-x64.upkg", "payload/bin/Updraft.chm"), ("mac-arm64", "updraft-fleet-1.2.3-macos-arm64.dmg", "A.app/Contents/Resources/Updraft.help/Contents/Info.plist")):
    for there in (True, False):
        check = module.Check(".", "1.2.3", "c")
        check.contents(platform, name, {"licences.txt": bytes, **({book: bytes} if there else {})})
        assert bool(check.faults) != there, check.faults
for name, wanted in (("updraft-1.2.3-windows9x-x86.upkg", {"Updraft.hlp"}), ("Updraft-1.2.3-windows-3.1-to-me.zip", {"Updraft.hlp"}), ("updraft-1.2.3-macos9-ppc.upkg", set()),
                     ("Updraft-Setup-1.2.3-windows-95-to-nt4.exe: windowsnt-x86", {"Updraft.hlp", "Updraft.chm"})):
    check = module.Check(".", "1.2.3", "c")
    check.contents("old-systems", name, {"licences.txt": bytes})
    assert {book for book in ("Updraft.hlp", "Updraft.chm") if any(book in fault for fault in check.faults)} == wanted, check.faults
print("check.py stops what it should")
