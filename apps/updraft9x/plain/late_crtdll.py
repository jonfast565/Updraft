#!/usr/bin/env python3
"""late_crtdll.py PROGRAM NM: takes CRTDLL.dll out of the DLLs that Windows loads for the program, and tells Start.cpp, which loads it by its full
name instead. To be run once, before the symbols are stripped."""
import struct
import subprocess
import sys

program, nm = sys.argv[1:]
symbols = subprocess.run([nm, program], check=True, capture_output=True, text=True).stdout.splitlines()
address = next(int(line.split()[0], 16) for line in symbols if line.endswith(" _updraft_late_import"))
with open(program, "rb") as f:
    data = bytearray(f.read())
header = struct.unpack_from("<I", data, 0x3C)[0] + 24
base = struct.unpack_from("<I", data, header + 28)[0]
count, size = struct.unpack_from("<H", data, header - 18)[0], struct.unpack_from("<H", data, header - 4)[0]
sections = [struct.unpack_from("<8sIIIIIIHHI", data, header + size + 40 * i) for i in range(count)]


def section(rva):
    return next(s for s in sections if s[2] <= rva < s[2] + max(s[1], s[3]))


def at(rva):
    s = section(rva)
    return rva - s[2] + s[4]


table = at(struct.unpack_from("<I", data, header + 96 + 8)[0])
found = []
while any(data[table + 20 * len(found):][:20]):
    found.append(bytes(data[table + 20 * len(found):][:20]))
late = [d for d in found if data[at(struct.unpack_from("<I", d, 12)[0]):][:11].lower() == b"crtdll.dll\0"]
if len(late) != 1:
    sys.exit(f"{program}: CRTDLL.dll is there {len(late)} times")
names, _, _, _, places = struct.unpack("<5I", late[0])
if not names or not section(places)[9] & 0x80000000:
    sys.exit(f"{program}: the places for CRTDLL's functions can't be written")
i = at(names)
while entry := struct.unpack_from("<I", data, i)[0]:
    if entry & 0x80000000:
        sys.exit(f"{program}: a function of CRTDLL without a name")
    i += 4
rest = b"".join(d for d in found if d != late[0])
data[table:table + 20 * len(found)] = rest + bytes(20)
where = at(address - base)
if data[where:where + 20] != struct.pack("<5I", 1, 1, 1, 1, 1):
    sys.exit(f"{program}: no place in Start.cpp")
data[where:where + 20] = late[0]
struct.pack_into("<I", data, header + 64, 0)   # its check sum; none
with open(program, "wb") as f:
    f.write(data)
