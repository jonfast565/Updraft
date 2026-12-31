"""Lint: cmake/LegacyCore.cmake lists everything its files need. The old clients have a build of their own, which the tests don't make: here the
objects of this build are asked instead. Usage: legacy_core_lint.py SRC BUILD NM"""
import os
import re
import subprocess
import sys

# file: what it needs only here, because the old clients compile it in another way or never call it
APART = {
    "libs/fleet/src/ProfilesFile": ["Fs"],  # reads a file by its path: only the console does, and the linker drops it
    "libs/legacy/src/HelpText": ["s_articles"],  # written by cmake/OldHelp.cmake
    "libs/settings/src/SettingCheck": ["StaticLayout", "Idn", "OwnFile", "Limits", "RepoRef"],  # not with UPDRAFT_SETTINGS_PLAIN
}


def listed(src):
    text = open(os.path.join(src, "cmake/LegacyCore.cmake")).read()
    loop = r'foreach\(_f IN ITEMS ([^)]*)\)\s*list\(APPEND _core "\$\{UPDRAFT_ROOT\}/(libs/\w+/src)/\$\{_f\}\.cpp"\)'
    files = [f"{folder}/{name}" for names, folder in re.findall(loop, text) for name in names.split()]
    files += re.findall(r'"\$\{UPDRAFT_ROOT\}/(libs/\w+/src/[\w/]+)\.cpp"', text)
    return list(dict.fromkeys(files))


def symbols(nm, build, file):
    _, lib, _, name = file.split("/", 3)
    path = f"{build}/libs/{lib}/CMakeFiles/updraft_{lib}.dir/src/{name}.cpp.o"
    if not os.path.exists(path):
        sys.exit(f"{file}.cpp is listed in cmake/LegacyCore.cmake, but there is no {path}")
    lines = subprocess.run([nm, "-P", path], capture_output=True, text=True, check=True).stdout.splitlines()
    return [line.split()[:2] for line in lines if len(line.split()) > 1]


def main():
    src, build, nm = sys.argv[1:4]
    files = listed(src)
    if len(files) < 200:
        sys.exit("cmake/LegacyCore.cmake can't be read any more: this lint has to follow it")
    there, needed = set(), {}
    for file in files:
        for name, kind in symbols(nm, build, file):
            if kind in "Uw":
                needed.setdefault(name, set()).add(file)
            else:
                there.add(name)
    missing = 0
    for name, users in sorted(needed.items()):
        users = {f for f in users if not any(part in name for part in APART.get(f, []))}
        if "updraft" in name and name not in there and users:
            missing += 1
            print(f"{name}\n  is needed by {', '.join(sorted(users))}, and no file in cmake/LegacyCore.cmake has it")
    sys.exit(1 if missing else 0)


main()
