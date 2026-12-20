"""Harness pass: a QtTest suite becomes a doctest suite on tests/support/Test.h. Only the test framework changes here;
Qt types in the bodies are left for the type pass."""

import re

from cxxscan import Source

TIMEOUT = "5000"   # QTRY_* default
LOW_PRECEDENCE = re.compile(r"&&|\|\||\?|(?<![=!<>&|^])=(?!=)|(?<![&])&(?![&=])|(?<![|])\|(?![|=])|\^|[+\-*/%&|^]=|<<=|>>=")
COMPARISON = re.compile(r"==|!=|<=|>=|(?<![<-])<(?![<=])|(?<![>-])>(?![>=])")
SKIP_FUNCS = {"init", "cleanup", "initTestCase", "cleanupTestCase", "initTestCase_data"}


class Report:
    def __init__(self):
        self.items = []

    def add(self, path, src, i, what):
        self.items.append(f"{path}:{src.line_of(i)}: {what}")


class Harness:
    CALLS = ["QVERIFY_THROWS_EXCEPTION", "QVERIFY_EXCEPTION_THROWN", "QVERIFY_THROWS_NO_EXCEPTION", "QVERIFY2", "QVERIFY", "QCOMPARE", "QTRY_VERIFY2_WITH_TIMEOUT", "QTRY_VERIFY_WITH_TIMEOUT", "QTRY_VERIFY2",
             "QTRY_VERIFY", "QTRY_COMPARE_WITH_TIMEOUT", "QTRY_COMPARE", "QSKIP", "QFAIL", "QFETCH_GLOBAL", "QFETCH",
             "QTest::qWaitFor", "QTest::qWait", "QTest::qSleep", "QTest::currentTestFunction", "QTest::currentDataTag",
             "QTest::currentTestFailed", "QTest::qFail", "QTest::newRow", "QTest::qExec"]

    def __init__(self, path, text, report):
        self.path, self.report = path, report
        self.src = Source(text)
        self.flags = set()
        self.slots = []        # (name, has_data) in declaration order
        self.suite = None
        self.columns = {}      # data function start -> [(type, name)]

    # --- entry -------------------------------------------------------------------------------------------------------
    def run(self):
        s = self.src
        self.suite_name = self.find_suite_name()
        self.in_suite = False
        body = self.rewrite(0, len(s.text))
        body = self.fix_includes(body)
        body = self.own_main(body)
        return body

    @staticmethod
    def own_main(text):
        """A suite with its own main(): the object it made for qExec goes (the runner makes the suite), and a Qt
        application there gets the Qt pump, so waits run its events."""
        if "::updraft::test::Main::run(" not in text:
            return text
        for suite in set(re.findall(r"UPDRAFT_(?:DATA_)?CASE\((\w+),", text)):
            text = re.sub(r"^[ \t]*" + suite + r"\s+\w+\s*;[ \t]*\n", "", text, flags=re.M)
        if re.search(r"\bQ(Core|Gui)?Application\s+\w+\s*\(", text) and "QtPump::install()" not in text:
            text = re.sub(r"^([ \t]*)return ::updraft::test::Main::run\(", r"\1::updraft::test::QtPump::install();\n\1return ::updraft::test::Main::run(", text, count=1, flags=re.M)
            text = re.sub(r'#include "Test.h"', '#include "QtPump.h"', text, count=1)
        return text

    # --- spans and calls -----------------------------------------------------------------------------------------
    def rewrite(self, a, b):
        """Text of [a, b) with every known call rewritten (recursively inside arguments)."""
        out, i = [], a
        while True:
            hit = self.next_call(i, b)
            if not hit:
                out.append(self.src.text[i:b])
                return "".join(out)
            name, start, op, cl = hit
            out.append(self.src.text[i:start])
            text, resume = self.call(name, start, op, cl)
            out.append(text)
            i = resume

    def next_call(self, a, b):
        best = None
        code = self.src.code
        for name in self.CALLS + ["QTest::addColumn", "QTEST_APPLESS_MAIN", "QTEST_GUILESS_MAIN", "QTEST_MAIN", "Q_OBJECT",
                                  "CLASS", "MOC", "SLOTS"]:
            m = self.find(name, a, b)
            if m and (best is None or m[1] < best[1]):
                best = m
        return best

    def find(self, name, a, b):
        code = self.src.code
        if name == "Q_OBJECT":
            m = re.compile(r"^[ \t]*Q_OBJECT\b[ \t]*\n?|(?<![A-Za-z0-9_])Q_OBJECT\b", re.M).search(code, a, b)
            return (name, m.start(), m.end(), m.end()) if m else None
        if name == "SLOTS":
            m = re.compile(r"\b(public|private|protected)\s+(slots|Q_SLOTS)\s*:(?!:)").search(code, a, b)
            return (name, m.start(), m.end(), m.end()) if m else None
        if name == "MOC":
            m = re.compile(r'#include\s+"[^"\n]*\.moc"[ \t]*\n?').search(self.src.text, a, b)
            return (name, m.start(), m.end(), m.end()) if m else None
        if name == "CLASS":
            m = re.compile(r"\b(class|struct)\s+(\w+)\s*(?:final\s*)?:\s*public\s+QObject\s*\{").search(code, a, b)
            return (name, m.start(), m.end() - 1, self.src.match(m.end() - 1)) if m else None
        if name == "QTest::addColumn":
            m = re.compile(r"(?<![A-Za-z0-9_:])QTest::addColumn\s*<").search(code, a, b)
            if not m:
                return None
            op = code.find("(", m.end())
            cl = self.src.match(op)
            return (name, m.start(), op, cl)
        for start, op, cl in self.src.find_calls(name, a, b):
            return (name, start, op, cl)
        return None

    def args(self, op, cl):
        return [self.rewrite(x, y).strip() for x, y in self.src.split_args(op, cl)]

    def call(self, name, start, op, cl):
        h = getattr(self, "on_" + re.sub(r"\W", "_", name))
        return h(name, start, op, cl)

    # --- assertions ------------------------------------------------------------------------------------------------
    @staticmethod
    def cond(expr):
        top = Harness.top_level(expr)
        if LOW_PRECEDENCE.search(top) or len(COMPARISON.findall(top)) > 1:
            return "(" + expr + ")"
        return expr

    @staticmethod
    def message(expr):
        """A message goes into `stream << message`: anything binding looser than << needs parentheses."""
        top = Harness.top_level(expr)
        if LOW_PRECEDENCE.search(top) or COMPARISON.search(top):
            return "(" + expr + ")"
        return expr

    @staticmethod
    def top_level(expr):
        """expr with everything inside brackets, strings and templates' angle pairs blanked."""
        masked = Source(expr).code
        out, depth = [], 0
        for ch in masked:
            if ch in "([{":
                depth += 1
                out.append(" ")
            elif ch in ")]}":
                depth -= 1
                out.append(" ")
            else:
                out.append(ch if depth == 0 else " ")
        return "".join(out)

    def on_QVERIFY(self, n, s, op, cl):
        a = self.args(op, cl)
        return f"REQUIRE({self.cond(a[0])})", cl + 1

    def on_QVERIFY2(self, n, s, op, cl):
        a = self.args(op, cl)
        return f"REQUIRE_MESSAGE({self.cond(a[0])}, {self.message(a[1])})", cl + 1

    def on_QVERIFY_THROWS_EXCEPTION(self, n, s, op, cl):
        a = self.args(op, cl)
        return f"REQUIRE_THROWS_AS({', '.join(a[1:])}, {a[0]})", cl + 1

    def on_QVERIFY_EXCEPTION_THROWN(self, n, s, op, cl):
        a = self.args(op, cl)
        return f"REQUIRE_THROWS_AS({a[0]}, {a[1]})", cl + 1

    def on_QVERIFY_THROWS_NO_EXCEPTION(self, n, s, op, cl):
        return f"REQUIRE_NOTHROW({', '.join(self.args(op, cl))})", cl + 1

    def on_QCOMPARE(self, n, s, op, cl):
        a = self.args(op, cl)
        return f"UPDRAFT_COMPARE({a[0]}, {a[1]})", cl + 1

    def on_QTRY_VERIFY(self, n, s, op, cl):
        a = self.args(op, cl)
        return f"UPDRAFT_TRY({a[0]}, {TIMEOUT})", cl + 1

    def on_QTRY_VERIFY_WITH_TIMEOUT(self, n, s, op, cl):
        a = self.args(op, cl)
        return f"UPDRAFT_TRY({a[0]}, {a[1]})", cl + 1

    def on_QTRY_VERIFY2(self, n, s, op, cl):
        a = self.args(op, cl)
        return f"UPDRAFT_TRY_MESSAGE({a[0]}, {self.message(a[1])}, {TIMEOUT})", cl + 1

    def on_QTRY_VERIFY2_WITH_TIMEOUT(self, n, s, op, cl):
        a = self.args(op, cl)
        return f"UPDRAFT_TRY_MESSAGE({a[0]}, {self.message(a[1])}, {a[2]})", cl + 1

    def on_QTRY_COMPARE(self, n, s, op, cl):
        a = self.args(op, cl)
        return f"UPDRAFT_TRY_COMPARE({a[0]}, {a[1]}, {TIMEOUT})", cl + 1

    def on_QTRY_COMPARE_WITH_TIMEOUT(self, n, s, op, cl):
        a = self.args(op, cl)
        return f"UPDRAFT_TRY_COMPARE({a[0]}, {a[1]}, {a[2]})", cl + 1

    def on_QSKIP(self, n, s, op, cl):
        return f"UPDRAFT_SKIP({self.args(op, cl)[0]})", cl + 1

    def on_QFAIL(self, n, s, op, cl):
        return f"FAIL({self.args(op, cl)[0]})", cl + 1

    def on_QFETCH(self, n, s, op, cl):
        a = self.args(op, cl)
        return f"UPDRAFT_FETCH({a[0]}, {a[1]})", cl + 1

    on_QFETCH_GLOBAL = on_QFETCH

    # --- QTest functions -------------------------------------------------------------------------------------------
    def on_QTest__qWait(self, n, s, op, cl):
        return f"::updraft::test::Wait::wait({self.args(op, cl)[0]})", cl + 1

    def on_QTest__qWaitFor(self, n, s, op, cl):
        a = self.args(op, cl)
        return f"::updraft::test::Wait::waitFor({a[0]}, {a[1] if len(a) > 1 else TIMEOUT})", cl + 1

    def on_QTest__qSleep(self, n, s, op, cl):
        self.flags.add("thread")
        return f"std::this_thread::sleep_for(std::chrono::milliseconds({self.args(op, cl)[0]}))", cl + 1

    def on_QTest__currentTestFunction(self, n, s, op, cl):
        return "::updraft::test::Current::function()", cl + 1

    def on_QTest__currentDataTag(self, n, s, op, cl):
        return "::updraft::test::Rows::currentTag().c_str()", cl + 1

    def on_QTest__currentTestFailed(self, n, s, op, cl):
        return "false /* a failed assertion ends the case */", cl + 1

    def on_QTest__qFail(self, n, s, op, cl):
        return f"FAIL({self.args(op, cl)[0]})", cl + 1

    def on_QTest__qExec(self, n, s, op, cl):
        a = self.args(op, cl)
        self.flags.add("own_main")
        if len(a) < 3:
            self.report.add(self.path, self.src, s, "QTest::qExec without argc/argv")
        return f"::updraft::test::Main::run({a[1]}, {a[2]})", cl + 1

    # --- data tables -----------------------------------------------------------------------------------------------
    def data_function_start(self, i):
        best = None
        for m in re.finditer(r"\bvoid\s+(\w+_data)\s*\(\s*\)", self.src.code[:i]):
            best = m.start()
        return best

    def on_QTest__addColumn(self, n, s, op, cl):
        code = self.src.code
        lt = code.find("<", s)
        typ = self.src.text[lt + 1:self.angle_end(lt)].strip()
        col = self.args(op, cl)[0]
        self.columns.setdefault(self.data_function_start(s), []).append((typ, col))
        return f"::updraft::test::Rows::column({col})", cl + 1

    def angle_end(self, lt):
        depth = 0
        for k in range(lt, len(self.src.code)):
            c = self.src.code[k]
            if c == "<":
                depth += 1
            elif c == ">":
                depth -= 1
                if depth == 0:
                    return k
        return None

    def on_QTest__newRow(self, n, s, op, cl):
        end = self.src.statement_end(cl + 1)
        head = f"::updraft::test::Rows::newRow({self.args(op, cl)[0]})"
        pieces = self.src.split_top(cl + 1, end, "<<")[1:]
        cols = self.columns.get(self.data_function_start(s), [])
        if len(pieces) != len(cols):
            self.report.add(self.path, self.src, s, f"newRow with {len(pieces)} values for {len(cols)} columns: values left as written")
            return head + self.rewrite(cl + 1, end), end
        vals = []
        for (typ, _), (a, b) in zip(cols, pieces):
            v = self.rewrite(a, b).strip()
            vals.append(f"{typ}{v}" if v.startswith("{") else f"static_cast<{typ}>({v})")
        return head + "".join(" << " + v for v in vals), end

    # --- suite structure -------------------------------------------------------------------------------------------
    def find_suite_name(self):
        """The test class: the one QTEST_*MAIN names, else (own main()) the one with slots."""
        code = self.src.code
        m = re.search(r"QTEST_\w*MAIN\s*\(\s*(\w+)\s*\)", code)
        if m:
            return m.group(1)
        if "QTest::qExec" in code:
            for c in re.finditer(r"\b(?:class|struct)\s+(\w+)\s*(?:final\s*)?:\s*public\s+QObject\s*\{", code):
                close = self.src.match(c.end() - 1)
                if close and re.search(r"\b(slots|Q_SLOTS)\s*:", code[c.end():close]):
                    return c.group(1)
        return None

    def on_Q_OBJECT(self, n, s, op, cl):
        return ("" if self.in_suite else self.src.text[s:op]), op

    def on_MOC(self, n, s, op, cl):
        return ("" if self.suite_name else self.src.text[s:op]), op

    def on_SLOTS(self, n, s, op, cl):
        return ("public:" if self.in_suite else self.src.text[s:op]), op

    def on_CLASS(self, n, s, op, cl):
        m = re.compile(r"\b(class|struct)\s+(\w+)").match(self.src.code, s)
        if m.group(2) != self.suite_name:
            return self.src.text[s:op] + self.rewrite(op, cl + 1), cl + 1
        self.suite = m.group(2)
        self.collect_slots(op, cl)
        head = self.src.text[s:op]
        if not self.keeps_qobject():
            head = re.sub(r"\s*(final\s*)?:\s*public\s+QObject\s*", " ", head).rstrip() + " "
        self.in_suite = True
        body = self.rewrite(op, cl + 1)
        self.in_suite = False
        resume = cl + 1
        tail = ""
        if self.src.code[resume:resume + 1] == ";":
            resume += 1
            tail = ";"
        regs = ""
        if "own_main" in self.flags or self.has_own_main():
            regs = "\n\n" + self.registrations()
        return head + body + tail + regs, resume

    def has_own_main(self):
        return re.search(r"QTest::qExec", self.src.code) is not None

    def keeps_qobject(self):
        rest = re.sub(r"\bQObject\b", "", self.src.code)
        rest = re.sub(r"\bQ(VERIFY2?|COMPARE|TRY_\w+|SKIP|FAIL|FETCH\w*|TEST_\w+|_OBJECT|_SLOTS|Test::\w+)\b", "", rest)
        return re.search(r"\bQ[A-Z]\w+|\bq[A-Z]\w*\(|\bqPrintable\b|\bqgetenv\b|\bqputenv\b", rest) is not None

    def collect_slots(self, op, cl):
        code = self.src.code
        label = re.compile(r"\b(?:(?:public|private|protected)\s*(slots|Q_SLOTS)?|signals|Q_SIGNALS)\s*:(?!:)")
        labels = [(m.start(), bool(m.group(1))) for m in label.finditer(code, op, cl)]
        names = []
        depth = 0
        k = op + 1
        while k < cl:
            ch = code[k]
            if ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
            elif depth == 0:
                m = re.compile(r"\bvoid\s+(\w+)\s*\(\s*\)").match(code, k)
                if m and self.in_slots(labels, k):
                    names.append(m.group(1))
                    k = m.end()
                    continue
            k += 1
        datas = {x[:-5] for x in names if x.endswith("_data")}
        self.slots = [(x, x in datas) for x in names if x not in SKIP_FUNCS and not x.endswith("_data")]

    @staticmethod
    def in_slots(labels, k):
        state = False
        for i, slot in labels:
            if i < k:
                state = slot
        return state

    def registrations(self):
        lines = []
        for name, data in self.slots:
            macro = "UPDRAFT_DATA_CASE" if data else "UPDRAFT_CASE"
            lines.append(f"{macro}({self.suite}, {name})")
        return "\n".join(lines) + "\n"

    def on_main(self, n, s, op, cl, kind):
        self.flags.add(kind)
        if not self.suite:
            self.report.add(self.path, self.src, s, "QTEST main without a test class")
        return self.registrations().rstrip("\n"), cl + 1

    def on_QTEST_APPLESS_MAIN(self, n, s, op, cl):
        return self.on_main(n, s, op, cl, "appless")

    def on_QTEST_GUILESS_MAIN(self, n, s, op, cl):
        return self.on_main(n, s, op, cl, "app")

    def on_QTEST_MAIN(self, n, s, op, cl):
        return self.on_main(n, s, op, cl, "app")

    # --- includes --------------------------------------------------------------------------------------------------
    def fix_includes(self, text):
        test_h = '#include "Test.h"'
        pat = re.compile(r'#include\s*<(QtTest|QtTest/QtTest|QTest|QtTest/qtest\.h)>[ \t]*')
        m = pat.search(text)
        if not m:
            return text
        extra = "\n#include <chrono>\n#include <thread>" if "thread" in self.flags else ""
        if self.path.startswith("tests/gui/"):   # Qt is allowed here: keep QtTest's input helpers (mouseClick, keyClick)
            if test_h in text or '#include "QtPump.h"' in text:
                return text
            return text[:m.start()] + test_h + "\n" + text[m.start():]
        qt = self.keeps_qobject() or re.search(r"\bQ[A-Z]\w+", re.sub(r"\bQ_OBJECT\b", "", text)) is not None
        repl = (test_h if test_h not in text and '#include "QtPump.h"' not in text else "") + ("\n#include <QtCore>" if qt else "") + extra
        text = pat.sub(lambda _: repl.lstrip("\n"), text, count=1)
        return pat.sub("", text)
