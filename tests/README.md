# Tests

Every suite is a doctest program (`tests/support/Test.h`), one executable per area, registered in
`tests/CMakeLists.txt`:

- `updraft_add_test(name [QT] [QT_APP] [OWN_MAIN] SOURCES … LIBS …)`: a backend suite. These are on their way to
  linking no Qt at all; `QT` (Qt types still used), `QT_APP` (a `QCoreApplication`) and `OWN_MAIN` mark the ones that
  are not there yet.
- `updraft_add_qt_test(name SOURCES … LIBS …)`: a GUI suite in `tests/gui`, under a `QApplication`. Qt, Widgets and
  QtTest's input helpers (`QTest::mouseClick`, `keyClick`) are allowed here.

## Writing a suite
A suite is a class; its public `void f()` members are cases, registered in order with `UPDRAFT_CASE(Suite, f)` (or
`UPDRAFT_DATA_CASE(Suite, f)` when `f_data()` adds rows). As in QtTest, one object serves the whole suite:
`initTestCase()` runs before the first case and `cleanupTestCase()` at exit; `init()` and `cleanup()` run around
every case, and `cleanup()` runs after a failure too.

| QtTest | here |
|---|---|
| `QVERIFY(c)` / `QVERIFY2(c, m)` | `REQUIRE(c)` / `REQUIRE_MESSAGE(c, m)`: put `&&`, `\|\|` or `?:` in double parentheses |
| `QCOMPARE(a, b)` | `UPDRAFT_COMPARE(a, b)` (floating point within qFuzzyCompare's tolerance, C strings by content) |
| `QTRY_VERIFY(c)` / `QTRY_COMPARE(a, b)` | `UPDRAFT_TRY(c, ms)` / `UPDRAFT_TRY_COMPARE(a, b, ms)` |
| `QSKIP(m)` | `UPDRAFT_SKIP(m)` (from `initTestCase`: the whole suite) |
| `QTest::addColumn<T>` / `newRow` / `QFETCH` | `Rows::column` / `Rows::newRow(tag) << T(v)` / `UPDRAFT_FETCH(T, name)` |
| `QTest::qWait` / `qWaitFor` | `Wait::wait(ms)` / `Wait::waitFor(pred, ms)`, with QtTest's timing |

Run one case with `-tc="Suite::case"`, a row with `-sc="tag"`; `--help` lists doctest's options.

## Moving suites off Qt: `tools/qt2std`
`tools/qt2std/qt2std.py harness PATH…` turned the QtTest suites into these, and `qt2std.py cmake` sets each suite's
flags. Both are idempotent: they only rewrite what is still in the old form, so they can be run again on any subset,
and each run checks that a second pass over its own output changes nothing. What they cannot convert is left alone
and listed in `tools/qt2std/qt2std-report.txt`.
