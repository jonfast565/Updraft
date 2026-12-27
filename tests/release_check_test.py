#!/usr/bin/env python3
"""tools/release/check.py stops a release that isn't complete, holds a part of Qt that may not be passed on, or has a program for another processor."""
import pathlib
import subprocess
import sys
import tempfile
import zipfile

CHECK = pathlib.Path(__file__).resolve().parents[1] / "tools/release/check.py"
COMMIT = "0" * 40


def program(machine):   # the head of a Windows program
    return b"MZ" + bytes(58) + (64).to_bytes(4, "little") + b"PE\0\0" + machine.to_bytes(2, "little") + bytes(20_000)


def run(change=None):   # makes the files of windows-x64 without the packages, for which zstd would be needed
    with tempfile.TemporaryDirectory() as folder:
        at = pathlib.Path(folder) / "windows-x64"
        at.mkdir()
        (at / "commit").write_text(COMMIT)
        for n in ("UpdraftSetup", "UpdraftFleetSetup", "UpdraftFleetServerSetup"):
            (at / f"{n}-1.2.3-windows-x64.exe").write_bytes(program(0x8664))
        files = {"updraftd.exe": program(0x8664), "Qt6Core.dll": program(0x8664), "licences/THIRD-PARTY.txt": b"text"}
        if change:
            change(at, files)
        with zipfile.ZipFile(at / "updraft-agent-1.2.3-windows-x64.zip", "w") as z:
            for name, data in files.items():
                z.writestr(name, data)
        done = subprocess.run([sys.executable, str(CHECK), folder, "1.2.3", COMMIT, "windows-x64"], capture_output=True, text=True)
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
expect(run(lambda at, f: (at / "UpdraftSetup-1.2.2-windows-x64.exe").write_bytes(b"x")), "UpdraftSetup-1.2.2-windows-x64.exe is no part of a release")
print("check.py stops what it should")
