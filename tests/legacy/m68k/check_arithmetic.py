#!/usr/bin/env python3
"""The 68K program's own multiplications, on an emulated 68000 (arithmetic.c). Part of that program's build where QEMU is installed.

    check_arithmetic.py <C compiler> <liblegacy_sodium.a> <libsodium's include folder>
"""
import pathlib
import shutil
import subprocess
import sys
import tempfile


def main() -> int:
    compiler, sodium, include = sys.argv[1:4]
    qemu = shutil.which("qemu-system-m68k")
    if not qemu:
        print("no qemu-system-m68k: the arithmetic for the 68000 was not checked")
        return 0
    here = pathlib.Path(__file__).resolve().parent
    root = pathlib.Path(compiler).resolve().parent.parent
    linker = pathlib.Path(compiler).with_name(pathlib.Path(compiler).name.removesuffix("gcc") + "ld.real")   # ld makes a Mac program
    libgcc = subprocess.run([compiler, "-print-libgcc-file-name"], check=True, capture_output=True, text=True).stdout.strip()
    with tempfile.TemporaryDirectory() as folder:
        made = []
        for name in ("start.S", "arithmetic.c"):
            made.append(f"{folder}/{name}.o")
            subprocess.run([compiler, "-Os", "-std=gnu17", "-DSODIUM_STATIC", "-I", include, "-c", str(here / name), "-o", made[-1]], check=True)
        program = f"{folder}/arithmetic"
        subprocess.run([str(linker), "--no-warn-rwx-segments", "-T", str(here / "link.ld"), "--gc-sections", "-o", program, *made, "--start-group", sodium,
                        str(root / "m68k-apple-macos/lib/libc.a"), libgcc, "--end-group"], check=True)
        try:
            said = subprocess.run([qemu, "-M", "virt", "-cpu", "m68000", "-m", "16", "-kernel", program, "-display", "none", "-serial", "stdio", "-monitor", "none", "-no-reboot"],
                                  capture_output=True, text=True, stdin=subprocess.DEVNULL, timeout=120).stdout.strip()
        except subprocess.TimeoutExpired:
            said = "no answer"
    print("arithmetic on a 68000:", said)
    return 0 if said == "right" else 1


if __name__ == "__main__":
    sys.exit(main())
