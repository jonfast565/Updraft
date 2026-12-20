#!/usr/bin/env python3
"""qt2std: moves Updraft's backend tests (and code still spelling Qt types) to standard C++.

  qt2std.py harness PATH...    QtTest suites -> doctest on tests/support/Test.h
  qt2std.py cmake              tests/CMakeLists.txt: flags for the converted suites (QT, QT_APP, OWN_MAIN)
  qt2std.py rename PATH...     code still on libs/core -> base and libs/qt_convert (rename.py's tables)

PATHs are files or directories (*.cpp, *.h, *.mm). Every pass is idempotent: it rewrites only constructs that are
still in the old form, so it can be run again on any subset (say, the files a report listed after a rule was added),
and a second run over its own output changes nothing (checked on every run). What it cannot convert is left as it
was and listed in the report (stderr and qt2std-report.txt)."""

import argparse
import os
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

    def split(self, paths, diff=False):
        """Moves the cases that check against Qt to tests/parity (split.py)."""
        from split import Splitter, ParityCMake
        sp, cm, changed = Splitter(str(ROOT), self.report), ParityCMake(str(ROOT)), 0
        for f in self.files(paths):
            if "tests/gui/" in str(f) or "tests/parity/" in str(f) or f.suffix != ".cpp":
                continue
            try:
                r = sp.split(str(f))
            except Exception as e:
                self.report.items.append(f"{f.relative_to(ROOT)}: split failed: {e!r}")
                continue
            if r is None:
                continue
            backend, ppath, parity = r
            changed += 1
            rel, prel = str(f.relative_to(ROOT)), os.path.relpath(ppath, ROOT)
            if diff:
                import difflib
                sys.stdout.writelines(difflib.unified_diff(f.read_text().splitlines(True), backend.splitlines(True), rel, rel + " (backend)", n=0))
                print(f"--- {prel}: {len(parity.splitlines())} lines")
                continue
            os.makedirs(os.path.dirname(ppath), exist_ok=True)
            pathlib.Path(ppath).write_text(parity)
            problem = cm.add(rel, prel)
            if problem:
                self.report.items.append(problem)
            if backend:
                f.write_text(backend)
            else:
                f.unlink()
                cm.remove(rel)
        print(f"split: {changed} file(s) {'would split' if diff else 'split'}")

    # Helpers whose std version is written by hand (tools/qt2std/replace/<same path>): the header is checked and
    # written as that file, with its companion sources, when its includers convert.
    REPLACE = {
        "tests/support/FakeGitHub.h": ["tests/support/FakeGitHub.cpp"],
        "tests/support/StaticHost.h": ["tests/support/StaticHost.cpp"],
        "tests/support/TestDownloads.h": ["tests/support/TestDownloads.cpp"],
    }
    # Shared helpers the GUI suites also use: once std, they include these Qt forwarding overloads for Qt suites.
    COMPANIONS = {
        "tests/setup/SetupFixture.h": "tests/gui/support/QtSetupFixture.h",
        "tests/setup/CustomPageSupport.h": "tests/gui/support/QtCustomPageSupport.h",
    }
    SKIP = ("tests/gui/", "tests/parity/", "tests/core/tst_qtjson.cpp", "tests/client/", "tests/uds/reference/",
            "tests/support/FakeGitHub.cpp", "tests/support/StaticHost.cpp", "tests/support/TestDownloads.cpp")

    def types(self, paths, diff=False, force=False):
        """The type pass (types_pass.py) over the given backend sources and the helper headers they include."""
        from types_pass import TypePass
        tp = TypePass(str(ROOT), self.report, force=force)
        sources = [str(f) for f in self.files(paths) if f.suffix in (".cpp", ".mm") and not any(d in str(f) for d in self.SKIP)]
        helpers = {str(f) for f in self.files(["tests"]) if f.suffix == ".h" and not any(d in str(f) for d in self.SKIP)}
        watchers = [str(f) for f in self.files(["tests/gui", "tests/parity"]) if f.suffix == ".cpp"]
        replace = {}
        for h, companions in self.REPLACE.items():
            src = ROOT / "tools/qt2std/replace" / h
            if src.exists() and TypePass.QT_LEFT.search((ROOT / h).read_text()):
                replace[str(ROOT / h)] = src.read_text()
        tp.dump = os.environ.get("QT2STD_DUMP")
        companions = {str(ROOT / h): str(ROOT / c) for h, c in self.COMPANIONS.items() if (ROOT / c).exists()}
        out = tp.run(sources, helpers, watchers, replace, companions)
        for h, companions in self.REPLACE.items():
            if str(ROOT / h) in out:
                for c in companions:
                    out[str(ROOT / c)] = (ROOT / "tools/qt2std/replace" / c).read_text()
        for path, text in sorted(out.items()):
            f = pathlib.Path(path)
            if diff:
                import difflib
                sys.stdout.writelines(difflib.unified_diff(f.read_text().splitlines(True), text.splitlines(True),
                                                           str(f.relative_to(ROOT)), "converted", n=0))
            else:
                f.write_text(text)
        print(f"types: {len(out)} file(s) {'would change' if diff else 'changed'}")

    def census(self, paths):
        """Counts Qt uses in the given sources and the tests/support headers they include (tests/gui excluded)."""
        from census import Census
        from clangtu import ClangTU
        ClangTU.setup(str(ROOT))
        backend = [f for f in self.files(paths) if "tests/gui/" not in str(f)]
        owned = {str(f) for f in backend} | {str(f) for f in self.files(["tests/support"])}
        c = Census(str(ROOT), owned)
        for f in backend:
            if f.suffix == ".h":
                continue
            tu, errors = ClangTU.parse(str(f))
            if errors:
                self.report.items.append(f"{f.relative_to(ROOT)}: not parsed: {errors[0]}")
                continue
            c.visit(tu)
        with open(ROOT / "tools/qt2std/census.txt", "w") as out:
            c.report(out)
        print(f"census: {sum(c.counts.values())} Qt sites in {len(backend)} files -> tools/qt2std/census.txt")

    def rename(self, paths, diff=False):
        from rename import RenamePass
        sources = [str(f) for f in self.files(paths) if f.suffix in (".cpp", ".mm")]
        out = RenamePass(str(ROOT), self.report).run(sources)
        for path, text in sorted(out.items()):
            f = pathlib.Path(path)
            if diff:
                import difflib
                sys.stdout.writelines(difflib.unified_diff(f.read_text().splitlines(True), text.splitlines(True),
                                                           str(f.relative_to(ROOT)), "renamed", n=0))
            else:
                f.write_text(text)
        print(f"rename: {len(out)} file(s) {'would change' if diff else 'changed'}")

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
    ap.add_argument("pass_", metavar="pass", choices=["harness", "cmake", "census", "types", "split", "rename"])
    ap.add_argument("paths", nargs="*")
    ap.add_argument("--diff", action="store_true", help="types: print the rewrite as a diff and write nothing")
    ap.add_argument("--force", action="store_true", help="types: print the diff even when the result does not compile")
    a = ap.parse_args()
    d = Driver()
    if a.pass_ == "harness":
        d.harness(a.paths)
    elif a.pass_ == "split":
        d.split(a.paths, a.diff)
    elif a.pass_ == "types":
        d.types(a.paths, a.diff, a.force)
    elif a.pass_ == "census":
        d.census(a.paths)
    elif a.pass_ == "rename":
        d.rename(a.paths, a.diff)
    elif a.pass_ == "cmake":
        from cmake_flags import CMakeFlags
        CMakeFlags(ROOT, d.flags, d.report).apply()
    d.finish()


if __name__ == "__main__":
    main()
