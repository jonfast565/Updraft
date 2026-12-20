"""tests/CMakeLists.txt after the harness pass: a converted suite gets the flags its source needs (QT: still uses Qt
types; QT_APP: needs a QCoreApplication; OWN_MAIN: has its own main()); a suite still on QtTest is registered with
updraft_add_qt_test (QApplication main, Qt allowed) when it lives in tests/gui. Idempotent: flags already there are kept, and a suite that no longer needs one loses it."""

import re

FLAG_FOR = {"qt": "QT", "app": "QT_APP", "own_main": "OWN_MAIN"}
CALL = re.compile(r"\b(updraft_add_test|updraft_add_qt_test)\(\s*(\w+)((?:\s+(?:QT|QT_APP|OWN_MAIN))*)\s+SOURCES\s+(\S+)")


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
        fn, name, _, first = m.groups()
        rel = "tests/" + first.replace("${CMAKE_CURRENT_SOURCE_DIR}/", "")
        src = self.root / rel
        if not src.exists():
            self.report.items.append(f"tests/CMakeLists.txt: {name}: source {rel} not found")
            return m.group(0)
        text = src.read_text()
        if re.search(r"QTEST_\w*MAIN|QTest::qExec", text):
            return m.group(0)   # not converted yet: a later run picks it up
        if rel.startswith("tests/gui/"):
            return f"updraft_add_qt_test({name} SOURCES {first}"
        wanted = set(self.flags.get(rel, []))
        if re.search(r"#include\s*<Q|\bQ[A-Z][a-z]\w*", text):
            wanted.add("qt")
        flags = [FLAG_FOR[f] for f in ("qt", "app", "own_main") if f in wanted]
        if "QT_APP" in flags and "OWN_MAIN" in flags:
            flags.remove("QT_APP")   # its own main makes the application object
        return f"updraft_add_test({name}{''.join(' ' + f for f in flags)} SOURCES {first}"
