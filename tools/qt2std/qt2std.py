#!/usr/bin/env python3
"""qt2std: moves Updraft's backend tests (and code still spelling Qt types) to standard C++.

  qt2std.py harness PATH...    QtTest suites -> doctest on tests/support/Test.h
  qt2std.py cmake              tests/CMakeLists.txt: flags for the converted suites (QT, QT_APP, OWN_MAIN)

PATHs are files or directories (*.cpp, *.h, *.mm). Every pass is idempotent: it rewrites only constructs that are
still in the old form, so it can be run again on any subset (say, the files a report listed after a rule was added),
and a second run over its own output changes nothing (checked on every run). What it cannot convert is left as it
was and listed in the report (stderr and qt2std-report.txt)."""

import argparse
import json
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from harness import Harness, Report  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parents[2]
FLAGS = ROOT / "tools" / "qt2std" / "flags.json"
SOURCES = {".cpp", ".h", ".mm"}


class Driver:
    def __init__(self):
        self.report = Report()
        self.flags = json.loads(FLAGS.read_text()) if FLAGS.exists() else {}

    @staticmethod
    def files(paths):
        for p in map(pathlib.Path, paths):
            p = p if p.is_absolute() else ROOT / p
            if p.is_dir():
                yield from sorted(f for f in p.rglob("*") if f.suffix in SOURCES)
            elif p.suffix in SOURCES:
                yield p

    def harness(self, paths):
        changed = 0
        for f in self.files(paths):
            rel = str(f.relative_to(ROOT))
            old = f.read_text()
            h = Harness(rel, old, self.report)
            try:
                new = h.run()
                again = Harness(rel, new, Report()).run()
            except Exception as e:   # one file the pass cannot read is reported, not fatal
                self.report.items.append(f"{rel}: harness failed: {type(e).__name__}: {e}: not written")
                continue
            if again != new:
                self.report.items.append(f"{rel}: not idempotent (a second run changes it): not written")
                continue
            kinds = h.flags | self.original_main(rel)
            if kinds or rel in self.flags:
                qt = {"qt"} if self.uses_qt(new) else set()
                self.flags[rel] = sorted((set(self.flags.get(rel, [])) - {"qt"}) | kinds | qt)
            if new != old:
                f.write_text(new)
                changed += 1
            FLAGS.write_text(json.dumps(self.flags, indent=1, sort_keys=True) + "\n")   # after every file: a crash loses nothing
        print(f"harness: {changed} file(s) changed", file=sys.stderr)

    @staticmethod
    def original_main(rel):
        """The suite's main kind from the last commit, so a file converted by an earlier (or interrupted) run still
        gets its flags."""
        import re
        import subprocess
        r = subprocess.run(["git", "-C", str(ROOT), "show", f"HEAD:{rel}"], capture_output=True, text=True)
        text = r.stdout if r.returncode == 0 else ""
        kinds = set()
        if re.search(r"QTest::qExec", text):
            kinds.add("own_main")
        elif re.search(r"QTEST_(GUILESS_)?MAIN", text):
            kinds.add("app")
        elif "QTEST_APPLESS_MAIN" in text:
            kinds.add("appless")
        return kinds

    @staticmethod
    def uses_qt(text):
        import re
        return re.search(r"#include\s*<Q|\bQ[A-Z][a-z]\w*\b", text) is not None

    def finish(self):
        out = ROOT / "tools" / "qt2std" / "qt2std-report.txt"
        out.write_text("\n".join(self.report.items) + ("\n" if self.report.items else ""))
        for line in self.report.items:
            print(line, file=sys.stderr)
        print(f"{len(self.report.items)} item(s) in {out.relative_to(ROOT)}", file=sys.stderr)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("pass_", metavar="pass", choices=["harness", "cmake"])
    ap.add_argument("paths", nargs="*")
    a = ap.parse_args()
    d = Driver()
    if a.pass_ == "harness":
        d.harness(a.paths)
    elif a.pass_ == "cmake":
        from cmake_flags import CMakeFlags
        CMakeFlags(ROOT, d.flags, d.report).apply()
    d.finish()


if __name__ == "__main__":
    main()
