#!/usr/bin/env python3
"""check_no_keys.py NM PROGRAM: fails when a program for an old system could make a key or a random number for one.

Those systems have no random source fit for keys (libs/legacy/cross/NoRandom.h). A computer's own key is worked out from the enrollment
code and the server's random bytes (legacy::Membership), which takes the one function in WORKS_ONE_OUT. The linker
drops what is not used; this proves it, from the program's symbols before they are stripped.
"""
import re
import subprocess
import sys

WORKS_ONE_OUT = re.compile(r"^(\.text\$)?[._]*crypto_sign(_ed25519)?_seed_keypair$")   # the same seed, the same key
MAKES_KEYS = re.compile(r"crypto_\w*keypair|crypto_\w*keygen|crypto_box_seal|generateKeyPair|11randomBytes|randombytes_(sysrandom|internal)")


def main():
    nm, program = sys.argv[1:3]
    lines = subprocess.run([nm, program], check=True, capture_output=True, text=True).stdout.splitlines()
    fields = [line.split() for line in lines]
    names = [f[-1] for f in fields if len(f) == 3]   # address, type, name; a dropped function leaves a name without an address
    if not any("crypto_hash_sha256" in n for n in names):   # every client and every installer has it
        print(f"{program}: has no symbols to check (is it stripped already?)")
        return 1
    bad = sorted({n for n in names if MAKES_KEYS.search(n) and not WORKS_ONE_OUT.match(n)})
    print("\n".join(f"{program}: contains {n}" for n in bad) if bad else "nothing in it makes a random key")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
