#!/usr/bin/env python3
"""check_flat_names.py FOLDER PROGRAM...: fails if a program takes a function from Windows that FOLDER (apps/updraft9x/win16/flat),
which stands in for the 32-bit system on Windows 3.1, doesn't have. The program would end there with a message as it starts."""
import pathlib
import re
import sys

from check_imports import Pe

TABLE = re.compile(r'\b(?:OF|CRT|CRT_CHAR)\((\w+)\)|\{\s*"(\w+)",')
there = {next(n for n in m.groups() if n) for f in pathlib.Path(sys.argv[1]).glob("*.cpp") for m in TABLE.finditer(f.read_text())}
missing = [f"{p}: Windows 3.1 has no {name} ({dll})" for p in sys.argv[2:] for dll, name in sorted(Pe(p).imports()) if name not in there]
print("\n".join(missing) if missing else f"every import is there on Windows 3.1, too ({len(there)} functions)")
sys.exit(1 if missing else 0)
