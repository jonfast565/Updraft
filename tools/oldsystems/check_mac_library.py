#!/usr/bin/env python3
"""check_mac_library.py NM PROGRAM: fails if a program for Mac OS X 10.9 takes something from the C++ library that came later.
Apple's current headers no longer say so for systems before 10.13."""
import subprocess, sys

LATER = {"bad_variant_access": "10.13", "bad_optional_access": "10.13", "bad_any_cast": "10.13", "align_val_t": "10.13",
         "uncaught_exceptions": "10.12", "shared_mutex": "10.12", "shared_timed_mutex": "10.12", "__ZdlPvm": "10.11", "__ZdaPvm": "10.11",
         "10filesystem": "10.15", "to_chars": "13.3", "from_chars": "26", "3pmr": "14", "verbose_abort": "13.3"}

names = subprocess.run([sys.argv[1], "-u", sys.argv[2]], capture_output=True, text=True, check=True).stdout.split()
found = [f"{n} (from {system})" for n in names for part, system in LATER.items() if part in n]
if found:
    sys.exit(f"{sys.argv[2]}: not in Mac OS X 10.9: " + ", ".join(sorted(found)))
print(f"{sys.argv[2].rsplit('/', 1)[-1]}: nothing newer than Mac OS X 10.9 ({len(names)} names)")
