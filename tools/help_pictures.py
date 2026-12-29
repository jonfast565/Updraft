#!/usr/bin/env python3
"""Cuts the pictures of the help (help/pictures) out of those that the window tests take. On a Mac:

  QT_QPA_PLATFORM=offscreen UPDRAFT_SCREENSHOTS=/tmp/shots build/mac-debug/tests/tst_fleet_window   (and the other suites named below)
  tools/help_pictures.py /tmp/shots"""
import pathlib
import subprocess
import sys

# picture: (what the test calls it, x, y, width, height)
CUTS = {
    "grant": ("accounts-15e-it-fits-light", 350, 245, 480, 286),        # tst_accounts_quick
    "rings": ("rollouts-3-ready-light", 484, 0, 696, 300),              # tst_rollouts_quick
    "schedule": ("schedules-8-form-light", 270, 24, 640, 510),          # tst_schedules_quick
    "whats-new": ("10-whats-new-light", 0, 0, 820, 290),                # tst_agent_looks
}


def cut(shots, folder):
    for name, (shot, x, y, width, height) in CUTS.items():
        subprocess.run(["sips", "--cropOffset", str(y), str(x), "-c", str(height), str(width), shots / f"{shot}.png", "--out", folder / f"{name}.png"], check=True, stdout=subprocess.DEVNULL)


if __name__ == "__main__":
    target = pathlib.Path(__file__).resolve().parent.parent / "help" / "pictures"
    target.mkdir(exist_ok=True)
    cut(pathlib.Path(sys.argv[1]), target)
