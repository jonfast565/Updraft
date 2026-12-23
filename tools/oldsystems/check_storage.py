#!/usr/bin/env python3
"""check_storage.py NM PROGRAM: fails when two variables of a Mac OS 9 program share one place in memory.

Retro68's linker puts `inline` and template variables on top of their neighbours without
tools/macos9/patches/retro68-weak-variables.patch: writing one then changes the other.
"""
import collections
import subprocess
import sys

nm, program = sys.argv[1:]
places = collections.defaultdict(set)
for line in subprocess.run([nm, program], check=True, capture_output=True, text=True).stdout.splitlines():
    parts = line.split()
    if len(parts) == 3 and parts[1] in "WVBb":
        places[parts[0]].add((parts[1], parts[2]))
bad = []
for at, symbols in sorted(places.items()):
    weak = {name for kind, name in symbols if kind in "WV" and not name.startswith(".")}
    data = {name for kind, name in symbols if kind in "Bb"}
    if weak & data and len(weak | data) > 1:   # a weak name that is also in .bss is a variable
        bad.append(f"  {at}: " + ", ".join(sorted(weak | data)))
if bad:
    sys.exit(f"{program}: these variables share their memory; the linker needs tools/macos9/patches/retro68-weak-variables.patch\n" + "\n".join(bad))
print("every variable has its own memory")
