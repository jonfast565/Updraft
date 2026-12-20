"""tests/CMakeLists.txt after the harness pass: a converted suite gets the flags its source needs (QT: still uses Qt
types; QT_APP: needs a QCoreApplication; OWN_MAIN: has its own main()); a suite still on QtTest is registered with
updraft_add_qt_test (QApplication main, Qt allowed) when it lives in tests/gui. Idempotent: flags already there are kept, and a suite that no longer needs one loses it."""

import re

FLAG_FOR = {"qt": "QT", "app": "QT_APP", "own_main": "OWN_MAIN"}
CALL = re.compile(r"\b(updraft_add_test|updraft_add_qt_test)\(\s*(\w+)((?:\s+(?:QT|QT_APP|OWN_MAIN))*)\s+SOURCES\s+(\S+)([^()]*)\)")
# What a suite that no longer uses Qt (or core, the Qt wrappers) stops linking.
QT_LIBS = re.compile(r"\s+(Qt6::\w+|Updraft::core)\b")


class CMakeFlags:
    def __init__(self, root, flags, report):
        self.root, self.flags, self.report = root, flags, report
        self.path = root / "tests" / "CMakeLists.txt"

    def apply(self):
        text = self.path.read_text()
        new = CALL.sub(self.one, text)
        if new != text:
            self.path.write_text(new)

    def one(self, m):
        fn, name, _, first, rest = m.groups()
        rel = "tests/" + first.replace("${CMAKE_CURRENT_SOURCE_DIR}/", "")
        src = self.root / rel
        if not src.exists():
            self.report.items.append(f"tests/CMakeLists.txt: {name}: source {rel} not found")
            return m.group(0)
        text = src.read_text()
        if re.search(r"QTEST_\w*MAIN|QTest::qExec", text):
            return m.group(0)   # not converted yet: a later run picks it up
        if rel.startswith("tests/gui/"):
            return f"updraft_add_qt_test({name} SOURCES {first}{rest})"
        wanted = set(self.flags.get(rel, []))
        extra = [self.root / "tests" / x for x in rest.split("LIBS")[0].split() if x.endswith((".cpp", ".mm")) and "$" not in x]
        if self.uses_qt(src) or self.local_qt(src) or any(x.exists() and self.uses_qt(x) for x in extra):
            wanted |= {"qt"} | {k for k, v in FLAG_FOR.items() if v in m.group(3).split()}   # a Qt suite keeps what it has
        else:
            wanted -= {"qt", "app"}   # a std suite needs no QCoreApplication either
            rest = self.std_libs(rest, src)
        flags = [FLAG_FOR[f] for f in ("qt", "app", "own_main") if f in wanted]
        if "QT_APP" in flags and "OWN_MAIN" in flags:
            flags.remove("QT_APP")   # its own main makes the application object
        return f"updraft_add_test({name}{''.join(' ' + f for f in flags)} SOURCES {first}{rest})"

    @staticmethod
    def uses_qt(src):
        from types_pass import Includes
        text = src.read_text()
        return re.search(r"#include\s*<Q", text) is not None or Includes.qt_left(text)

    @staticmethod
    def local(src):
        return [h for h in (src.parent / i for i in re.findall(r'#include "([^"]+)"', src.read_text())) if h.exists()]

    def local_qt(self, src):
        """A local header still on Qt keeps the suite on the QT flag (its Qt overloads and Qt Core)."""
        return any(self.uses_qt(h) for h in self.local(src))

    def std_libs(self, rest, src):
        """Drops Qt and core from LIBS unless something the suite includes still names core."""
        if any("updraft/core/" in h.read_text() for h in self.local(src)) or "updraft/core/" in src.read_text():
            return re.sub(r"\s+Qt6::\w+\b", "", rest)
        return QT_LIBS.sub("", rest)
