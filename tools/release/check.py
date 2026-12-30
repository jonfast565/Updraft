#!/usr/bin/env python3
"""Is a release complete, from one commit, and may it be passed on? Writes SHA256SUMS and downloads.md, the part of the notes about the files.
  check.py FOLDER VERSION COMMIT PLATFORM...      (release.sh check)"""
import hashlib
import io
import json
import os
import pathlib
import re
import struct
import subprocess
import sys
import tarfile
import tempfile
import zipfile

ALL = {   # platform: (what the notes call it, {file: what it is})
    "windows-x64": ("Windows 10 and later, x64", {
        "Updraft-{v}-windows-x64.msi": "Updraft, and Updraft Fleet if ticked", "UpdraftFleetServer-{v}-windows-x64.msi": "Fleet server",
        "updraft-agent-{v}-windows-x64.zip": "Agent, the files alone",
        "Updraft-{v}-windows-2000-to-8.1.msi": "Updraft for Windows 2000 to 8.1",
        "updraft-{v}-windows-x64.upkg": "", "updraft-fleet-{v}-windows-x64.upkg": "", "updraft-fleet-server-{v}-windows-x64.upkg": ""}),
    "windows-arm64": ("Windows 11, Arm", {
        "Updraft-{v}-windows-arm64.msi": "Updraft, and Updraft Fleet if ticked", "UpdraftFleetServer-{v}-windows-arm64.msi": "Fleet server",
        "updraft-agent-{v}-windows-arm64.zip": "Agent, the files alone",
        "updraft-{v}-windows-arm64.upkg": "", "updraft-fleet-{v}-windows-arm64.upkg": "", "updraft-fleet-server-{v}-windows-arm64.upkg": ""}),
    "mac-arm64": ("macOS {macos} and later, Apple silicon", {
        "Updraft-Setup-{v}-macos-arm64.dmg": "Updraft, and Updraft Fleet if ticked",
        "updraft-window-{v}-macos-arm64.dmg": "", "updraft-fleet-{v}-macos-arm64.dmg": "Fleet console alone, with the server",
        "updraft-{v}-macos-arm64.upkg": ""}),
    "linux-x64": ("Debian 13 and later, x64", {
        "Updraft-Setup-{v}-linux-x64": "Updraft, and Updraft Fleet if ticked", "updraft-agent_{v}_amd64.deb": "Agent alone",
        "updraft-{v}-linux-x64.upkg": "", "updraft-window-{v}-linux-x64.upkg": "", "updraft-fleet-{v}-linux-x64.upkg": "", "updraft-fleet-server-{v}-linux-x64.upkg": "Fleet server"}),
    "linux-arm64": ("Debian 13 and later, Arm", {
        "Updraft-Setup-{v}-linux-arm64": "Updraft, and Updraft Fleet if ticked", "updraft-agent_{v}_arm64.deb": "Agent alone",
        "updraft-{v}-linux-arm64.upkg": "", "updraft-window-{v}-linux-arm64.upkg": "", "updraft-fleet-{v}-linux-arm64.upkg": "", "updraft-fleet-server-{v}-linux-arm64.upkg": "Fleet server"}),
    "old-systems": ("Old systems", {
        "Updraft-Setup-{v}-windows-95-to-nt4.exe": "Windows 95, 98, Me, NT 3.1 to 4", "Updraft-Setup-{v}-windows-3.1.exe": "Windows 3.1",
        "Updraft-Installer-{v}-macos-6-to-8-68k.bin": "System 6 to Mac OS 8.1, 68K", "Updraft-Installer-{v}-macos-7-to-9-powerpc.bin": "Mac OS 7.1.2 to 9, PowerPC",
        "Updraft-{v}-macosx-intel.pkg": "Mac OS X 10.9 and later, Intel",
        "Updraft-{v}-windows-3.1-to-me.zip": "Windows 3.1, 95, 98, Me, the files alone", "Updraft-{v}-windows-nt-3.1-to-8.1.zip": "Windows NT 3.1 to 8.1, the files alone",
        "Updraft-{v}-macos-6-to-8-68k.zip": "System 6 to Mac OS 8.1, 68K, the files alone", "Updraft-{v}-macos-7-to-9-powerpc.zip": "Mac OS 7.1.2 to 9, PowerPC, the files alone",
        "Updraft-{v}-macosx-intel.zip": "Mac OS X 10.9 and later, Intel, the files alone",
        "Updraft-{v}-riscos-5.zip": "RISC OS 5",
        "updraft-{v}-windows9x-x86.upkg": "", "updraft-{v}-windowsnt-x86.upkg": "", "updraft-{v}-macos9-ppc.upkg": "",
        "updraft-{v}-macos9-m68k.upkg": "", "updraft-{v}-macosx-x86.upkg": "", "updraft-{v}-riscos-arm.upkg": ""}),
}
# The parts of Qt that Updraft ships are all under the LGPL. Others (Virtual Keyboard, HTTP Server, Quick 3D, Charts, ...) are GPL or commercial only,
# and Qt's own tools put some of them into a package unasked. A new one is looked up at https://doc.qt.io/qt-6/licensing.html before it gets in here.
QT_MAY = set("""Core Gui Network OpenGL OpenGLWidgets Widgets Svg SvgWidgets DBus Concurrent Xml PrintSupport Qml QmlModels QmlMeta QmlWorkerScript QmlCore
    Quick QuickTemplates2 QuickLayouts QuickShapes WaylandClient WaylandEglClientHwIntegration WlShellIntegration XcbQpa EglFSDeviceIntegration""".split())
QT_LIBRARY = re.compile(r"(?:^|/)(?:lib)?Qt6?([A-Z][A-Za-z0-9]*)(?:\.framework/|\.dll$|\.so(?:\.|$)|\.dylib$)")
QT_NEVER = re.compile(r"virtualkeyboard|qtquick3d|qtcharts|qtlottie|qtgraphs", re.I)
MACHINE = {"x64": 0x8664, "arm64": 0xAA64, "x86": 0x14C}
BOXES = {"windows-3.1.exe": {"windows9x-x86"}, "nt4.exe": {"windows9x-x86", "windowsnt-x86"}, "powerpc.bin": {"macos9-ppc"}, "68k.bin": {"macos9-m68k"}}   # the clients in each installer for old systems
HELP = [("mac-", r"updraft-(window|fleet)-\d", "Updraft.help/Contents/Info.plist"), ("windows-", r"updraft-(fleet-)?\d", "bin/Updraft.chm"),
        ("old-systems", r".*(windows9x-x86|windowsnt-x86|windows-3\.1-to-me|windows-nt-3)", "Updraft.hlp"), ("old-systems", r".*(windowsnt-x86|windows-nt-3)", "Updraft.chm")]   # the packages of programs with a window
BOX = b"UPDRAFT-BOX-1\n"   # tools/oldsystems/box.py


class Check:
    def __init__(self, folder, version, commit):
        self.folder, self.version, self.commit = pathlib.Path(folder), version, commit
        self.faults, self.macos = [], ""

    def fault(self, text):
        self.faults.append(text)

    def names(self, platform):
        return {n.format(v=self.version): what for n, what in ALL[platform][1].items()}

    def platform(self, platform):
        at = self.folder / platform
        if not at.is_dir():
            return self.fault(f"{platform}: not built")
        if (at / "commit").read_text().strip() != self.commit:
            self.fault(f"{platform}: built from another commit")
        there = {f.name for f in at.iterdir()} - {"commit"}
        for name in sorted(self.names(platform).keys() - there):
            self.fault(f"{platform}: {name} is missing")
        for name in sorted(there - self.names(platform).keys()):
            self.fault(f"{platform}: {name} is no part of a release")
        for name in sorted(there & self.names(platform).keys()):
            self.file(platform, at / name)

    def file(self, platform, path):
        if path.stat().st_size < 10_000:
            self.fault(f"{path.name}: only {path.stat().st_size} bytes")
        elif path.suffix == ".upkg":
            self.contents(platform, path.name, self.package(path))
            if platform != "old-systems":   # their clients don't update from GitHub
                self.home(path.name, self.package(path))
        elif path.suffix == ".zip":
            with zipfile.ZipFile(path) as z:
                self.contents(platform, path.name, {n: (lambda n=n: z.read(n)) for n in z.namelist()})
                self.home(path.name, {n: (lambda n=n: z.read(n)) for n in z.namelist()})
        elif path.suffix == ".dmg":
            self.image(platform, path)
        elif path.suffix == ".msi":
            self.installer(platform, path)
        elif path.suffix == ".pkg":
            self.mac_package(path)
        elif path.suffix == ".bin":   # MacBinary: a header of 128 bytes, then the data fork, whose length is in it
            data = path.read_bytes()
            self.box(platform, path.name, data[128:128 + struct.unpack_from(">I", data, 83)[0]])
        elif path.suffix == ".exe":
            data = path.read_bytes()
            if path.name.endswith("windows-3.1.exe"):
                self.windows16(path.name, data)
            else:
                self.windows("windows-x86" if platform == "old-systems" else platform, path.name, data)
            if platform == "old-systems":
                self.box(platform, path.name, data)

    # Without the root the agent never offers to keep Updraft up to date, and nothing else would show that.
    def home(self, name, files):
        root = os.environ.get("UPDRAFT_HOME_ROOT", "").encode()
        if root and name.startswith((f"updraft-{self.version}-", "updraft-agent-")) and not any(root in read() for read in files.values()):
            self.fault(f"{name}: doesn't have the root certificate of cmake/UpdraftHome.cmake")

    def installer(self, platform, path):   # a database of Windows Installer, whose summary names the processor
        data, arch = path.read_bytes(), "x86" if "-2000-to-" in path.name else platform.split("-")[1]
        named = {"x86": b"Intel;", "x64": b"x64;", "arm64": b"Arm64;"}[arch]
        if data[:8] != bytes.fromhex("d0cf11e0a1b11ae1") or named not in data:
            self.fault(f"{path.name}: is no .msi for {arch}")

    def box(self, platform, name, data):   # an installer for old systems: the packages follow the program, then their list
        try:
            if not data.endswith(BOX):
                raise ValueError
            end = len(data) - len(BOX) - 8
            start = end - int(data[end:end + 8])
            listed, at = json.loads(data[start:end]), 0
            packages = {}
            for part in listed["parts"]:
                if hashlib.sha256(data[at:at + part["size"]]).hexdigest() != part["sha256"]:
                    raise ValueError
                packages[part["platform"]] = data[at:at + part["size"]]
                at += part["size"]
        except (ValueError, KeyError):
            return self.fault(f"{name}: what is in it is damaged")
        wanted = next(systems for ending, systems in BOXES.items() if name.endswith(ending))
        if at != start or packages.keys() - {""} != wanted or listed["version"] != self.version:
            self.fault(f"{name}: has other clients in it, or another version")
        for system in sorted(packages.keys() & wanted):
            with tempfile.NamedTemporaryFile(suffix=".upkg") as file:
                file.write(packages[system])
                file.flush()
                self.contents(platform, f"{name}: {system}", self.package(file.name))

    def mac_package(self, path):   # opened, not installed
        with tempfile.TemporaryDirectory() as at:
            root = pathlib.Path(at) / "all"
            if subprocess.run(["pkgutil", "--expand-full", path, root], capture_output=True).returncode != 0:
                return self.fault(f"{path.name}: is no package of Mac OS X")
            root = root / "updraft.pkg"   # beside it are the pages that the Installer shows
            if not root.is_dir() or f' version="{self.version}"' not in (root / "PackageInfo").read_text():
                self.fault(f"{path.name}: is another version")
            files = {str(f.relative_to(root)): f.read_bytes for f in root.rglob("*") if f.is_file()}
            self.contents("old-systems", path.name, files)
            for program in ("Payload/new/updraft-client", "Payload/new/Updraft.app/Contents/MacOS/Updraft"):
                if program not in files or subprocess.run(["lipo", "-archs", root / program], capture_output=True, text=True).stdout.strip() != "x86_64":
                    self.fault(f"{path.name}: has no {program.rsplit('/', 1)[-1]} for Intel")

    @staticmethod
    def package(path):   # a .upkg is a tar, compressed with zstd
        data = subprocess.run(["zstd", "-dcq", "--long=31", path], check=True, stdout=subprocess.PIPE).stdout
        tar = tarfile.open(fileobj=io.BytesIO(data))
        return {m.name: (lambda m=m: tar.extractfile(m).read()) for m in tar.getmembers() if m.isfile()}

    def image(self, platform, path):
        with tempfile.TemporaryDirectory() as at:
            subprocess.run(["hdiutil", "attach", "-quiet", "-nobrowse", "-readonly", "-mountpoint", at, path], check=True)
            try:
                root = pathlib.Path(at)
                files = {str(f.relative_to(root)): f.read_bytes for f in root.rglob("*") if f.is_file() and not f.is_symlink()}
                self.contents(platform, path.name, files)
                self.mac(path.name, root)
            finally:
                subprocess.run(["hdiutil", "detach", "-quiet", at], check=True)

    def contents(self, platform, name, files):
        parts = set()
        for f in files:
            library = QT_LIBRARY.search(f)
            if library and library.group(1) not in QT_MAY:
                parts.add("Qt" + library.group(1))
            elif QT_NEVER.search(f) and not library:
                parts.add(f.rsplit("/", 1)[-1])
        for part in sorted(parts):
            self.fault(f"{name}: {part} is a part of Qt that may not be passed on like this, or a new one (QT_MAY in check.py)")
        own = platform == "old-systems" and name.endswith(".upkg")   # it replaces programs beside the licences that came first
        if not own and not any(re.search(r"licences(/THIRD-PARTY)?\.txt$", f) for f in files):
            self.fault(f"{name}: has no licences of others in it")
        # without its book a program would still show the help, in a window of its own: nobody would notice
        for system, named, book in HELP:
            if platform.startswith(system) and re.match(named, name) and not any(f.endswith(book) for f in files):
                self.fault(f"{name}: has no {book} in it")
        if platform.startswith("windows-"):
            for f, read in files.items():
                if f.lower().endswith((".exe", ".dll")):
                    self.windows(platform, f"{name}: {f}", read())

    @staticmethod
    def arm64ec(data, at):
        """Code for ARM64 that programs for x64 can call: its header says x64. Microsoft's own runtime for ARM64 has such a file."""
        try:
            sections, optional = struct.unpack_from("<H", data, at + 6)[0], struct.unpack_from("<H", data, at + 20)[0]
            config = struct.unpack_from("<I", data, at + 24 + 112 + 10 * 8)[0]   # the load configuration's place in memory
            for i in range(sections):
                size, start, length, offset = struct.unpack_from("<IIII", data, at + 24 + optional + i * 40 + 8)
                if config and start <= config < start + max(size, length):
                    place = offset + config - start
                    return struct.unpack_from("<I", data, place)[0] >= 0xD0 and struct.unpack_from("<Q", data, place + 0xC8)[0] != 0   # CHPEMetadataPointer
        except struct.error:
            pass
        return False

    def windows(self, platform, name, head):
        at = struct.unpack_from("<I", head, 0x3C)[0] if head[:2] == b"MZ" else 0
        machine = struct.unpack_from("<H", head, at + 4)[0] if 0 < at < len(head) - 6 else 0
        arch = platform.split("-")[1]
        if machine != MACHINE[arch] and not (arch == "arm64" and machine == MACHINE["x64"] and self.arm64ec(head, at)):
            self.fault(f"{name}: is no program for {platform}")

    def windows16(self, name, head):   # Windows 3.1 without Win32s starts 16-bit programs only, and none that asks for a later Windows
        at = struct.unpack_from("<I", head, 0x3C)[0] if head[:2] == b"MZ" else 0
        if not 0 < at < len(head) - 0x40 or head[at:at + 2] != b"NE" or head[at + 0x36] != 2 or struct.unpack_from("<H", head, at + 0x3E)[0] > 0x30A:
            self.fault(f"{name}: is no 16-bit program for Windows 3.1")

    def mac(self, name, root):
        for f in root.rglob("*"):
            if f.is_symlink() or not f.is_file() or f.open("rb").read(4) != b"\xcf\xfa\xed\xfe":
                continue
            said = subprocess.run(["otool", "-l", f], check=True, capture_output=True, text=True).stdout
            for minos in re.findall(r"\bminos (\d+(?:\.\d+)?)", said):
                self.macos = max(self.macos, minos, key=lambda v: [int(n) for n in v.split(".")] if v else [0])
            if "/opt/homebrew" in subprocess.run(["otool", "-L", f], check=True, capture_output=True, text=True).stdout:
                self.fault(f"{name}: {f.name} needs Homebrew")

    def write(self, platforms):
        files = sorted((f for p in platforms for f in (self.folder / p).iterdir() if f.name != "commit"), key=lambda f: f.name)
        sums = "".join(f"{hashlib.sha256(f.read_bytes()).hexdigest()}  {f.name}\n" for f in files)
        (self.folder / "SHA256SUMS").write_text(sums)
        text = ["## Downloads", "", "| System | | File |", "|---|---|---|"]
        for p in ALL:
            if p in platforms:
                system = ALL[p][0].format(macos=self.macos.removesuffix(".0"))
                text += [f"| {system} | {what} | `{n}` |" for n, what in self.names(p).items() if what]
        text += ["", "The other `.upkg` files are what agents update themselves with. `SHA256SUMS` has the checksums."]
        left = [p for p in ALL if p not in platforms]
        if left:
            text += ["", "Not in this release: " + "; ".join(ALL[p][0].format(macos="").replace("macOS  and later", "macOS") for p in left) + "."]
        if "mac-arm64" in platforms and "Developer ID" not in self.team:
            text += ["", "The Mac apps are not notarized by Apple: macOS asks before it opens them the first time (**Privacy & Security**, **Open Anyway**)."]
        (self.folder / "downloads.md").write_text("\n".join(text) + "\n")
        return files

    team = ""   # what the Mac apps are signed with, once there is a Developer ID


def main():
    folder, version, commit, platforms = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
    check = Check(folder, version, commit)
    for p in platforms:
        check.platform(p)
    if check.faults:
        sys.exit("The release isn't complete:\n  " + "\n  ".join(check.faults))
    files = check.write(platforms)
    print(f"{version}: {len(files)} files, {sum(f.stat().st_size for f in files) / 1e6:.0f} MB, checked. SHA256SUMS is written")


if __name__ == "__main__":
    main()
