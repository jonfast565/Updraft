#include "../support/TestUtil.h"
#include "updraft/base/Regex.h"
#include "updraft/core/QtJson.h"
#include "updraft/uds/Compiler.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include <QtTest>

using namespace updraft::uds;

namespace {
CompileResult compile(const QString &src, const QString &target = "linux-x64", const QString &payload = {},
                      const QMap<QString, QString> &defines = {}, const QMap<QString, QByteArray> &files = {})
{
    CompileOptions o;
    o.target = *Target::parse(target.toStdString());
    o.payloadDir = updraft::test::u8(payload);
    o.defines = updraft::test::u8(defines);
    if (!files.isEmpty()) {
        o.includeRoot = "/root";
        o.readFile = [files](const std::string &p) -> std::optional<std::string> {
            const auto it = files.constFind(QString::fromStdString(p));
            if (it == files.cend()) return std::nullopt;
            return it->toStdString();
        };
    }
    return compileSource("/root/main.uds", src.toUtf8(), o);
}

QStringList opsOf(const std::vector<Instr> &c)
{
    QStringList l;
    for (const Instr &i : c) l << QString::fromStdString(i.op);
    return l;
}

QString messages(const CompileResult &r)
{
    QStringList l;
    for (const auto &d : r.diagnostics) l << QString::fromStdString(d.toString());
    return l.join('\n');
}
} // namespace


// validateField as it was in Qt types, kept to check the std version against.
namespace reference {
bool validateField(const FieldIR &f, const QString &value, QString *normalized, QString *why)
{
    auto fail = [&](const QString &m) { if (why) *why = m; return false; };
    const QString kind = QString::fromStdString(f.kind);
    QStringList options;
    for (const auto &o : f.options) options << QString::fromStdString(o);
    const QString pattern = QString::fromStdString(f.pattern);
    QString v = value;
    if (kind == u"check") {
        const QString l = v.trimmed().toLower();
        const bool on = l == u"1" || l == u"true" || l == u"yes" || l == u"on";
        const bool off = l.isEmpty() || l == u"0" || l == u"false" || l == u"no" || l == u"off";
        if (!on && !off) return fail(QStringLiteral("'%1' is not a yes/no value").arg(value));
        if (f.required && !on) return fail(QStringLiteral("must be ticked"));
        if (normalized) *normalized = on ? QStringLiteral("1") : QStringLiteral("0");
        return true;
    }
    for (const QChar c : v)
        if (c.unicode() < 0x20 || c.unicode() == 0x7f) return fail(QStringLiteral("contains a control character"));
    if (f.required && v.trimmed().isEmpty()) return fail(QStringLiteral("is required"));
    if ((kind == u"combo" || kind == u"radio") && !(v.isEmpty() && !f.required) && !options.contains(v))
        return fail(QStringLiteral("'%1' is not one of: %2").arg(v, options.join(u", ")));
    if (!pattern.isEmpty() && !v.isEmpty()) {
        const auto re = updraft::base::Regex::compile(pattern.toStdString());
        if (!re || !re->matchesWhole(v.toStdString())) return fail(QStringLiteral("'%1' does not match %2").arg(v, pattern));
    }
    if (normalized) *normalized = v;
    return true;
}
} // namespace reference

class TstUdsCompile : public QObject {
    Q_OBJECT
private slots:
    void validateFieldMatchesQt()
    {
        // pieces chosen for the edges: Unicode spaces (trimmed by both), letters whose case mapping reaches ASCII
        // (Kelvin sign, dotted I), full-width letters, control characters, '%1' (Qt's arg placeholder)
        const QStringList bits = {"on", "OFF", "Yes", "no", "true", "1", "0", " ", "\t", "\u00a0", "\u2003", "\u0085", "\u212a",
                                  "\u0130", "\uff2f\uff2e", "\n", "\x7f", "\x01", "a", "b", "a|b", "80", "x y", "\u00e9", "%1", "$"};
        const std::vector<std::vector<std::string>> optionSets = {{}, {"a", "b"}, {"a", "80", "\u00e9"}, {"x y", " "}};
        const std::vector<std::string> patterns = {"", "[0-9]+", "a.*", "\\p{L}+", "(?i)on"};
        const std::vector<std::string> kinds = {"text", "check", "dir", "combo", "radio"};
        QRandomGenerator rng(20261219);
        for (int i = 0; i < 40000; ++i) {
            FieldIR f;
            f.kind = kinds[rng.bounded(int(kinds.size()))];
            f.required = rng.bounded(2);
            f.options = optionSets[rng.bounded(int(optionSets.size()))];
            f.pattern = patterns[rng.bounded(int(patterns.size()))];
            QString value;
            for (int n = rng.bounded(4); n > 0; --n) value += bits[rng.bounded(int(bits.size()))];
            QString qn, qw;
            std::string sn, sw;
            const bool want = reference::validateField(f, value, &qn, &qw);
            const bool got = validateField(f, value.toStdString(), &sn, &sw);
            const QString ctx = QStringLiteral("%1 '%2'").arg(QString::fromStdString(f.kind), value);
            QVERIFY2(got == want, qPrintable(ctx));
            if (want) QVERIFY2(QString::fromStdString(sn) == qn, qPrintable(ctx));
            else QVERIFY2(QString::fromStdString(sw) == qw, qPrintable(ctx + " " + qw + " vs " + QString::fromStdString(sw)));
        }
    }
    // Columns after non-ASCII text count UTF-16 units (an emoji is two), as the Qt compiler always did; editors and
    // the CLI's file:line:col depend on it.
    void columnsCountUtf16UnitsAfterNonAsciiText()
    {
        const auto r = compile(QString::fromUtf8("Section \"Main\"\n  DetailPrint \"Über 😀\" extra\nSectionEnd\n"));
        QVERIFY(!r.ok());
        QVERIFY2(messages(r).startsWith("/root/main.uds:2:"), qPrintable(messages(r)));
        const auto u = compile(QString::fromUtf8("Section \"Main\"\n  IntOp $0 \"é😀\" + $NOPE\nSectionEnd\n"));
        QVERIFY(!u.ok());
        QCOMPARE(messages(u).section('\n', 0, 0), QString("/root/main.uds:2:20: error: undefined variable $NOPE"));   // bytes would say 22
    }

    // ---------- preprocessor ----------
    void definesAndConditionals()
    {
        const auto r = compile(R"(
!define A 1
!ifdef A
  Name "has-a"
!else
  Name "no-a"
!endif
!ifndef B
  Version "2.0.0"
!endif
!if "${OS}" == "linux"
  Product "on-linux"
!else
  Product "elsewhere"
!endif
)");
        QVERIFY2(r.ok(), qPrintable(messages(r)));
        QCOMPARE(r.program->name, std::string("has-a"));
        QCOMPARE(r.program->version, std::string("2.0.0"));
        QCOMPARE(r.program->product, std::string("on-linux"));
        const auto w = compile("!if \"${OS}\" == \"linux\"\nProduct \"p\"\n!else\nProduct \"q\"\n!endif\n", "windows-x64");
        QCOMPARE(w.program->product, std::string("q"));
    }

    void cliDefinesAndNesting()
    {
        const auto r = compile("!ifdef X\n!ifdef Y\nName \"xy\"\n!else\nName \"x\"\n!endif\n!else\nName \"none\"\n!endif\n",
                               "linux-x64", {}, {{"X", "1"}});
        QVERIFY(r.ok());
        QCOMPARE(r.program->name, std::string("x"));
    }

    void commentsContinuationBomCrlf()
    {
        const QByteArray src = QByteArray("\xEF\xBB\xBF") + "Name \"a ; not a comment\" ; real comment\r\n"
                               "/* block\r\n comment */ Version \"1.0.0\"\r\n"
                               "# hash comment\r\n"
                               "Product \\\r\n  \"cont\"\r\n";
        CompileOptions o;
        o.target = *Target::parse("linux-x64");
        const auto r = compileSource("m.uds", src, o);
        QVERIFY2(r.ok(), qPrintable(messages(r)));
        QCOMPARE(r.program->name, std::string("a ; not a comment"));
        QCOMPARE(r.program->version, std::string("1.0.0"));
        QCOMPARE(r.program->product, std::string("cont"));
    }

    void trailingBackslashInPathIsNotContinuation()
    {
        const auto r = compile("Name \"x\"\nInstallDir \"C:\\Program Files\\Acme\\\"\nProduct \"p\"\n");
        QVERIFY2(r.ok(), qPrintable(messages(r)));
        QCOMPARE(r.program->installDir, std::string("C:\\Program Files\\Acme\\"));
        QCOMPARE(r.program->product, std::string("p"));
    }

    void includes()
    {
        const QMap<QString, QByteArray> files = {{"/root/inc/a.uds", "!include \"b.uds\"\nName \"from-a\"\n"},
                                                 {"/root/inc/b.uds", "!define FROMB yes\n"}};
        const auto r = compile("!include \"inc/a.uds\"\nProduct \"${FROMB}\"\n", "linux-x64", {}, {}, files);
        QVERIFY2(r.ok(), qPrintable(messages(r)));
        QCOMPARE(r.program->name, std::string("from-a"));
        QCOMPARE(r.program->product, std::string("yes"));
    }

    void includeErrorsCarryChain()
    {
        const QMap<QString, QByteArray> files = {{"/root/inc/a.uds", "Version \"nope\"\n"}};
        const auto r = compile("\n!include \"inc/a.uds\"\n", "linux-x64", {}, {}, files);
        QVERIFY(!r.ok());
        QCOMPARE(r.diagnostics.front().file, std::string("/root/inc/a.uds"));
        QCOMPARE(r.diagnostics.front().line, 1);
        QCOMPARE(r.diagnostics.front().includedFrom, std::vector<std::string>{"/root/main.uds:2"});
    }

    void includeEscapesRootRefused()
    {
        const QMap<QString, QByteArray> files = {{"/etc/passwd", "x"}};
        const auto r = compile("!include \"../etc/passwd\"\n", "linux-x64", {}, {}, files);
        QVERIFY(!r.ok());
        QVERIFY(messages(r).contains("outside the include root"));
        CompileOptions o;
        const auto none = compileSource("m.uds", "!include \"x\"\n", o); // no root: includes disabled
        QVERIFY(messages(none).contains("not available"));
    }

    void includeCycle()
    {
        const QMap<QString, QByteArray> files = {{"/root/a.uds", "!include \"b.uds\"\n"}, {"/root/b.uds", "!include \"a.uds\"\n"}};
        const auto r = compile("!include \"a.uds\"\n", "linux-x64", {}, {}, files);
        QVERIFY(messages(r).contains("include cycle"));
    }

    void macros()
    {
        const auto r = compile(R"(
!macro Two a b
  DetailPrint "${a}-${b}"
!macroend
Function f
  !insertmacro Two "x" "y"
  !insertmacro Two 1 2
FunctionEnd
)");
        QVERIFY2(r.ok(), qPrintable(messages(r)));
        const auto &c = r.program->functions[0].code;
        QCOMPARE(c.size(), 2);
        QCOMPARE(c[0].args[0], QStringLiteral("x-y"));
        QCOMPARE(c[1].args[0], QStringLiteral("1-2"));
        QVERIFY(!compile("!insertmacro Nope\n").ok());
        QVERIFY(!compile("!macro M a\n!macroend\n!insertmacro M\n").ok());
        QVERIFY(!compile("!macro M a\nDetailPrint \"x\"\n").ok()); // no !macroend
    }

    void reservedDefineRejected() { QVERIFY(!compile("!define If 1\n").ok()); }

    void preprocessorErrors_data()
    {
        QTest::addColumn<QString>("src");
        QTest::addColumn<QString>("needle");
        QTest::newRow("else w/o if") << "!else\n" << "!else without !if";
        QTest::newRow("endif w/o if") << "!endif\n" << "!endif without !if";
        QTest::newRow("open if") << "!ifdef X\n" << "without matching !endif";
        QTest::newRow("unknown directive") << "!wat\n" << "unknown preprocessor directive";
        QTest::newRow("!error") << "!error \"boom\"\n" << "boom";
        QTest::newRow("unterminated quote") << "Name \"abc\n" << "unterminated string";
        QTest::newRow("unterminated comment") << "/* x\n" << "unterminated /*";
        QTest::newRow("recursive define") << "!define A ${A}\nName \"${A}\"\n" << "did not converge";
    }
    void preprocessorErrors()
    {
        QFETCH(QString, src);
        QFETCH(QString, needle);
        const auto r = compile(src);
        QVERIFY(!r.ok());
        QVERIFY2(messages(r).contains(needle), qPrintable(messages(r)));
    }

    // ---------- header ----------
    void header()
    {
        const auto r = compile(R"(
Product "acme-app"
Name "Acme"
Version "1.2.3-rc.1"
InstallDir "/generic"
InstallDir.linux "/specific"
InstallDir.macos "/mac"
RequestExecutionLevel user
Page welcome
Page finish /run "$INSTDIR/x"
Var a
Var /GLOBAL B
)");
        QVERIFY2(r.ok(), qPrintable(messages(r)));
        QCOMPARE(r.program->installDir, std::string("/specific"));
        QCOMPARE(r.program->execLevel, std::string("user"));
        QCOMPARE(r.program->pages.size(), std::size_t(2));
        QCOMPARE(r.program->pages[1].args, std::vector<std::string>({"/run", "$INSTDIR/x"}));
        QCOMPARE(r.program->vars, std::vector<std::string>({"A", "B"}));
        QCOMPARE(compile("InstallDir \"/generic\"\nInstallDir.windows \"w\"\n").program->installDir, std::string("/generic"));
    }

    // ---------- semantic errors ----------
    void semanticErrors_data()
    {
        QTest::addColumn<QString>("src");
        QTest::addColumn<QString>("needle");
        auto fn = [](const QString &body) { return "Function f\n" + body + "\nFunctionEnd\n"; };
        QTest::newRow("bad version") << "Version \"1.0\"\n" << "not a valid semantic version";
        QTest::newRow("mac bundle id") << "MacBundleId \"acme\"\n" << "MacBundleId must be reverse DNS";
        QTest::newRow("requires kind") << "Requires memory 4GB\n" << "unknown kind 'memory'";
        QTest::newRow("requires os") << "Requires os \"amiga\"\n" << "Requires os takes";
        QTest::newRow("requires size") << "Requires diskspace lots\n" << "one size such as 500MB";
        QTest::newRow("requires runtime unknown") << "Requires runtime java \"17\"\n" << "unknown runtime; give /detect";
        QTest::newRow("requires runtime version") << "Requires runtime vcredist-x64 \"new\"\n" << "is not a version";
        QTest::newRow("requires installer path") << "Requires runtime dotnet \"8.0\" /installer \"../x.exe\"\n" << "/installer must be a file in the payload";
        QTest::newRow("requires flag") << "Requires os \"linux\" /installer \"x\"\n" << "Requires os has no flag /installer";
        QTest::newRow("requires literal") << "Requires command \"$X\"\n" << "must be literal";
        QTest::newRow("requires check undefined") << "Requires check Nope\n" << "undefined validate function 'Nope'";
        QTest::newRow("requires check writes") << "Requires check C\nFunction C\n  CreateDirectory \"/tmp/x\"\nFunctionEnd\n" << "Requires check 'C' uses CreateDirectory";
        QTest::newRow("bad product") << "Product \"bad id\"\n" << "invalid product id";
        QTest::newRow("bad exec level") << "RequestExecutionLevel root\n" << "must be 'admin' or 'user'";
        QTest::newRow("bad page") << "Page bogus\n" << "unknown page type";
        QTest::newRow("/if unknown") << "Var A\nPage custom \"p\"\n  Field text A \"a\" /if NOPE\nPageEnd\n" << "/if needs a check field earlier on this page";
        QTest::newRow("/if not a check") << "Var A\nVar B\nPage custom \"p\"\n  Field text A \"a\"\n  Field text B \"b\" /if A\nPageEnd\n" << "/if needs a check field";
        QTest::newRow("/if later field") << "Var A\nVar B\nPage custom \"p\"\n  Field text B \"b\" /if A\n  Field check A \"a\"\nPageEnd\n" << "/if needs a check field earlier";
        QTest::newRow("cmd outside block") << "Delete \"x\"\n" << "must be inside a Section or Function";
        QTest::newRow("unknown cmd") << fn("Frobnicate 1") << "unknown command";
        QTest::newRow("undefined label") << fn("Goto nowhere") << "undefined label 'nowhere'";
        QTest::newRow("undefined function") << fn("Call missing") << "undefined function";
        QTest::newRow("undefined var") << fn("DetailPrint \"$nope\"") << "undefined variable $NOPE";
        QTest::newRow("out var undefined") << fn("StrCpy $zzz 1") << "undefined variable";
        QTest::newRow("out var not var") << fn("StrCpy zzz 1") << "must be a variable";
        QTest::newRow("readonly var") << fn("StrCpy $PREV_VERSION 1") << "read-only";
        QTest::newRow("bad escape") << fn("DetailPrint \"a $\\q\"") << "invalid escape";
        QTest::newRow("stray dollar") << fn("DetailPrint \"cost $ 5\"") << "stray '$'";
        QTest::newRow("too few args") << fn("Delete") << "expects 1 argument";
        QTest::newRow("too many args") << fn("Delete a b") << "expects 1 argument";
        QTest::newRow("messagebox no SD") << fn("MessageBox MB_OK \"x\"") << "requires /SD";
        QTest::newRow("messagebox bad type") << fn("MessageBox MB_NOPE \"x\" /SD IDOK") << "invalid MessageBox type";
        QTest::newRow("messagebox bad SD") << fn("MessageBox MB_OK \"x\" /SD MAYBE") << "invalid /SD";
        QTest::newRow("dup label") << fn("a:\na:") << "defined twice";
        QTest::newRow("unclosed if") << fn("${If} 1 == $0") << "unclosed";
        QTest::newRow("stray endif") << fn("${EndIf}") << "no matching opener";
        QTest::newRow("else twice") << fn("${If} $0 == 1\n${Else}\n${Else}\n${EndIf}") << "without ${If}";
        QTest::newRow("bad cond") << fn("${If} $0 ==\n${EndIf}") << "expected a condition";
        QTest::newRow("unknown ${}") << fn("${Foo}") << "undefined constant ${Foo}";
        QTest::newRow("bad version cond") << fn("${If} \"abc\" V< \"1.0.0\"\n${EndIf}") << "not a valid version";
        QTest::newRow("foreach non-var") << fn("${ForEach} x 1 3\n${EndForEach}") << "writable variable";
        QTest::newRow("section no end") << "Section \"a\"\n" << "Section without SectionEnd";
        QTest::newRow("function no end") << "Function f\n" << "Function without FunctionEnd";
        QTest::newRow("nested section") << "Section \"a\"\nSection \"b\"\nSectionEnd\nSectionEnd\n" << "inside another";
        QTest::newRow("dup section id") << "Section \"a\" X\nSectionEnd\nSection \"b\" X\nSectionEnd\n" << "duplicate section id";
        QTest::newRow("unknown callback") << "Function .onBogus\nFunctionEnd\n" << "unknown callback";
        QTest::newRow("dup function") << "Function f\nFunctionEnd\nFunction f\nFunctionEnd\n" << "defined twice";
        QTest::newRow("File with variable") << fn("File \"$INSTDIR\\x\"") << "literal paths";
        QTest::newRow("File traversal") << fn("File \"..\\x\"") << "stay inside";
        QTest::newRow("File absolute") << fn("File \"/etc/passwd\"") << "stay inside";
        QTest::newRow("flag needs value") << fn("File /x") << "needs a value";
        QTest::newRow("cmd outside after section") << "Section \"a\"\nSectionEnd\nDetailPrint \"x\"\n" << "must be inside";
    }
    void semanticErrors()
    {
        QFETCH(QString, src);
        QFETCH(QString, needle);
        const auto r = compile(src);
        QVERIFY2(!r.ok(), "expected a compile error");
        QVERIFY2(messages(r).contains(needle), qPrintable(QStringLiteral("wanted '%1' in:\n%2").arg(needle, messages(r))));
    }

    void diagnosticsHaveLocation()
    {
        const auto r = compile("Name \"x\"\n\n  Version \"nope\"\n");
        QVERIFY(!r.ok());
        const auto &d = r.diagnostics.front();
        QCOMPARE(d.file, std::string("/root/main.uds"));
        QCOMPARE(d.line, 3);
        QCOMPARE(d.col, 11); // column of the offending token (indent restored)
        QVERIFY(d.toString().starts_with("/root/main.uds:3:11: error:"));
    }

    // ---------- platform handling and folding ----------
    void platformOpRejected()
    {
        const QString s = "Function f\nChmod \"x\" 0755\nFunctionEnd\n";
        QVERIFY(compile(s, "linux-x64").ok());
        QVERIFY(compile(s, "macos-arm64").ok());
        const auto w = compile(s, "windows-x64");
        QVERIFY(!w.ok());
        QVERIFY(messages(w).contains("not supported on windows"));
        // behind a platform guard the same op is fine everywhere
        const QString g = "Function f\n${If} ${IsMacOS}\nChmod \"x\" 0755\n${EndIf}\nFunctionEnd\n";
        QVERIFY(compile(g, "windows-x64").ok());
        QVERIFY(compile(g, "windows-x64").program->functions[0].code.empty());
        const QString sfx = "Function f\nChmod.macos \"x\" 0755\nFunctionEnd\n";
        QVERIFY(compile(sfx, "windows-x64").ok());
        QCOMPARE(compile(sfx, "macos-x64").program->functions[0].code.size(), 1);
    }

    void constantFoldingRemovesDeadBranches()
    {
        const QString s = R"(
Function f
  ${If} ${IsWindows}
    DetailPrint "win"
  ${ElseIf} ${IsMacOS}
    DetailPrint "mac"
  ${Else}
    DetailPrint "lin"
  ${EndIf}
FunctionEnd
)";
        for (const auto &[target, expect] : {std::pair{"windows-x64", "win"}, {"macos-arm64", "mac"}, {"linux-x64", "lin"}}) {
            const auto r = compile(s, target);
            QVERIFY2(r.ok(), qPrintable(messages(r)));
            const auto &c = r.program->functions[0].code;
            QCOMPARE(c.size(), 1);
            QCOMPARE(c[0].args[0], QString(expect));
        }
        // constant comparisons, version compares, negation, &&/||
        const auto k = compile(R"(
Function f
  ${If} "1.2.0" V< "1.10.0" && ! ${IsWindows}
    DetailPrint "yes"
  ${EndIf}
  ${If} 3 > 5 || "a" == "b"
    DetailPrint "never"
  ${EndIf}
  ${While} 1 == 2
    DetailPrint "never"
  ${EndWhile}
FunctionEnd
)", "linux-x64");
        QVERIFY2(k.ok(), qPrintable(messages(k)));
        QCOMPARE(opsOf(k.program->functions[0].code), QStringList({"DetailPrint"}));
    }

    void dynamicBranchesLowerToJumps()
    {
        const auto r = compile(R"(
Function f
  ${If} $0 == 1
    DetailPrint "one"
  ${ElseIf} $0 == 2
    DetailPrint "two"
  ${Else}
    DetailPrint "other"
  ${EndIf}
  DetailPrint "after"
FunctionEnd
)");
        QVERIFY2(r.ok(), qPrintable(messages(r)));
        const auto &c = r.program->functions[0].code;
        QCOMPARE(opsOf(c), QStringList({"__jf", "DetailPrint", "__jmp", "__jf", "DetailPrint", "__jmp", "DetailPrint", "DetailPrint"}));
        QCOMPARE(c[0].target, 3); // first test failed -> ElseIf test
        QCOMPARE(c[3].target, 6); // second test failed -> Else body
        QCOMPARE(c[2].target, 7); // end of first branch -> after the block
        QCOMPARE(c[5].target, 7);
        QCOMPARE(c[0].data["k"].asString(), std::string("cmp"));
    }

    void loopsAndLabelsLower()
    {
        const auto r = compile(R"(
Function f
  ${ForEach} $0 1 3
    DetailPrint "$0"
  ${EndForEach}
  start:
  ${While} $1 < 3
    IntOp $1 $1 + 1
  ${EndWhile}
  StrCmp $1 3 start
  Goto start
FunctionEnd
)");
        QVERIFY2(r.ok(), qPrintable(messages(r)));
        const auto &c = r.program->functions[0].code;
        QCOMPARE(opsOf(c), QStringList({"StrCpy", "__jf", "DetailPrint", "IntOp", "__jmp", "__jf", "IntOp", "__jmp", "StrCmp", "__jmp"}));
        QCOMPARE(c[1].target, 5);  // loop exit
        QCOMPARE(c[4].target, 1);  // back to test
        QCOMPARE(c[5].target, 8);
        QCOMPARE(c[7].target, 5);
        QCOMPARE(c[8].args[2], QStringLiteral("5")); // StrCmp label resolved to instruction index
        QCOMPARE(c[9].target, 5);
    }

    void nofailAndFlags()
    {
        const auto r = compile("Function f\nDelete \"x\" /nofail\nRMDir /r \"d\"\nExecWait \"cmd\" $0 /timeout 500\nFunctionEnd\n");
        QVERIFY2(r.ok(), qPrintable(messages(r)));
        const auto &c = r.program->functions[0].code;
        QVERIFY(c[0].nofail);
        QCOMPARE(c[1].flags.at("r"), std::vector<std::string>({"1"}));
        QCOMPARE(c[2].flags.at("timeout"), std::vector<std::string>({"500"}));
        QCOMPARE(c[2].args, std::vector<std::string>({"cmd", "0"}));
    }

    void absolutePosixPathIsNotAFlag()
    {
        const auto r = compile("Function f\nDelete /tmp/x\nCreateDirectory /opt\nFunctionEnd\n");
        QVERIFY2(r.ok(), qPrintable(messages(r)));
        QCOMPARE(r.program->functions[0].code[0].args[0], QStringLiteral("/tmp/x"));
        QCOMPARE(r.program->functions[0].code[1].args[0], QStringLiteral("/opt"));
    }

    // ---------- wizard branding ----------
    void wizardBranding()
    {
        QTemporaryDir d;
        QDir(d.path()).mkpath("art");
        for (const char *f : {"art/logo.png", "art/side.jpg"}) {
            QFile file(QDir(d.path()).filePath(QLatin1String(f)));
            QVERIFY(file.open(QIODevice::WriteOnly));
            file.write("img");
        }
        const QString src = "WizardIcon \"art/logo.png\"\nWizardImage \"art/./side.jpg\"\nWizardColor \"#0f766e\"\n";
        const auto r = compile(src, "linux-x64", d.path());
        QVERIFY2(r.ok(), qPrintable(messages(r)));
        QCOMPARE(r.program->wizardIcon, std::string("art/logo.png"));
        QCOMPARE(r.program->wizardImage, std::string("art/side.jpg"));
        QCOMPARE(r.program->wizardColor, std::string("#0F766E"));
        const auto back = Program::fromJson(r.program->toJson());
        QVERIFY(back);
        QCOMPARE(back->wizardIcon, r.program->wizardIcon);
        QCOMPARE(back->wizardImage, r.program->wizardImage);
        QCOMPARE(back->wizardColor, r.program->wizardColor);
        // unbranded scripts keep their compiled form: no "wizard" key
        QVERIFY(!compile("Name \"x\"\n").program->toJson().contains("wizard"));
        // a per-OS line only counts on that OS
        QVERIFY(compile("WizardColor.windows \"#112233\"\n").program->wizardColor.empty());

        const auto bad = [&](const QString &line, const QString &needle) {
            const auto e = compile(line + "\n", "linux-x64", d.path());
            return !e.ok() && messages(e).contains(needle) ? QString() : messages(e);
        };
        QCOMPARE(bad("WizardColor \"teal\"", "must be a colour"), QString());
        QCOMPARE(bad("WizardColor \"#12345\"", "must be a colour"), QString());
        QCOMPARE(bad("WizardIcon \"/etc/logo.png\"", "stay inside"), QString());
        QCOMPARE(bad("WizardIcon \"../logo.png\"", "stay inside"), QString());
        QCOMPARE(bad("WizardImage \"$INSTDIR/x.png\"", "literal path"), QString());
        QCOMPARE(bad("WizardImage \"art/side.gif\"", "must be a .png"), QString());
        QCOMPARE(bad("WizardIcon \"art/missing.png\"", "not a file in the payload"), QString());
        QCOMPARE(bad("WizardIcon", "expects 1 argument"), QString());
        QCOMPARE(bad("Section \"a\"\nWizardColor \"#000000\"\nSectionEnd", "only allowed outside"), QString());
    }

    // ---------- File resolution ----------
    void fileResolution()
    {
        QTemporaryDir d;
        QDir root(d.path());
        root.mkpath("bin/lib");
        root.mkpath("empty/sub");
        auto write = [&](const QString &p, const QByteArray &c, QFileDevice::Permissions perm = {}) {
            QFile f(root.filePath(p));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write(c);
            f.close();
            if (perm) f.setPermissions(perm);
        };
        write("bin/app", "A", QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        write("bin/lib/x.dat", "X");
        write("bin/skip.tmp", "T");
        write("a.txt", "a");
        write("b.txt", "b");
        const QString body = "Function f\n%1\nFunctionEnd\n";
        auto entries = [&](const QString &line) {
            const auto r = compile(body.arg(line), "linux-x64", d.path());
            if (!r.ok()) return QJsonArray{QJsonObject{{"error", messages(r)}}};
            return updraft::QtJson::toQt(r.program->functions[0].code[0].data).toArray();
        };
        auto dests = [](const QJsonArray &a) {
            QStringList l;
            for (const auto &v : a) l << (v.toObject().contains("dir") ? "dir:" + v.toObject()["dir"].toString() : v.toObject()["dest"].toString());
            return l;
        };

        QCOMPARE(dests(entries("File \"*.txt\"")), QStringList({"a.txt", "b.txt"}));
        QCOMPARE(dests(entries("File \"bin/app\"")), QStringList({"app"})); // dir part is not kept without /r
        QCOMPARE(dests(entries("File /r /x \"*.tmp\" \"bin\"")),
                 QStringList({"dir:bin", "bin/app", "dir:bin/lib", "bin/lib/x.dat"}));
        QCOMPARE(dests(entries("File /r \"bin\\*\"")), QStringList({"app", "dir:lib", "lib/x.dat", "skip.tmp"}));
        QCOMPARE(dests(entries("File /oname=sub/renamed.txt \"a.txt\"")), QStringList({"sub/renamed.txt"}));
        QCOMPARE(dests(entries("File /r \"empty\"")), QStringList({"dir:empty", "dir:empty/sub"}));

        const auto app = entries("File \"bin/app\"")[0].toObject();
        QCOMPARE(app["size"].toInt(), 1);
        QCOMPARE(app["sha256"].toString(), QStringLiteral("559aead08264d5795d3909718cdd05abd49572e84fe55590eef31a88a08fdffd"));
        QCOMPARE(app["src"].toString(), QStringLiteral("bin/app"));
#ifndef Q_OS_WIN
        QCOMPARE(app["mode"].toInt(), 0755);
        QCOMPARE(entries("File \"a.txt\"")[0].toObject()["mode"].toInt(), 0644);
#endif
        QVERIFY(entries("File \"nothing*\"")[0].toObject().contains("error"));
        QVERIFY(entries("File /oname=x \"*.txt\"")[0].toObject()["error"].toString().contains("exactly one"));
        QVERIFY(entries("File \"bin\"")[0].toObject().contains("error")); // directory without /r matches nothing
        // duplicate destination from two patterns
        QVERIFY(entries("File \"a.txt\" \"a.txt\"")[0].toObject()["error"].toString().contains("same destination"));
        // without a payload dir nothing is resolved (lint)
        QVERIFY(compile(body.arg("File \"anything\""), "linux-x64").ok());
        // dead code is never resolved
        QVERIFY(compile(body.arg("${If} ${IsWindows}\nFile \"missing\"\n${EndIf}"), "linux-x64", d.path()).ok());
#ifndef Q_OS_WIN
        QVERIFY(QFile::link(root.filePath("a.txt"), root.filePath("lnk.txt")));
        QVERIFY(entries("File \"lnk.txt\"")[0].toObject()["error"].toString().contains("symlink"));
#endif
    }

    void lintCoversAllPlatforms()
    {
        const QString src = "Function f\n${If} ${IsMacOS}\nChmod \"x\" 1\n${EndIf}\n${If} ${IsWindows}\nFrobnicate\n${EndIf}\nFunctionEnd\n";
        CompileOptions o;
        const auto d = lintSource("m.uds", src.toUtf8(), o);
        QVERIFY(hasErrors(d));
        QVERIFY2(d.size() == 1, qPrintable(QString::number(d.size()) + ": " + (d.empty() ? QString() : QString::fromStdString(d[0].toString() + " | " + d.back().toString())))); // dead-branch Chmod is fine; unknown command reported once
        QVERIFY(d[0].message.find("unknown command") != std::string::npos);
    }

    // Activation URLs are read as RFC 3986 ASCII URLs (base::Url) and kept as written, scheme and host lower-cased: an
    // escape is not decoded (QUrl turned %2F into '/', a different path), a host stays in its ASCII (punycode) form, and
    // a URL with spaces, broken escapes or non-ASCII is refused rather than repaired.
    void activationUrlsAreReadStrictly()
    {
        const auto activation = [](const QString &url, const QString &deactivate = {}) {
            const QString d = deactivate.isEmpty() ? QString() : " /deactivate " + deactivate;
            return compile("Product \"p\"\nVersion \"1.0.0\"\nVar K\nActivation \"" + url + "\" /page p /key K" + d +
                           "\nPage custom \"p\"\nField text K \"k\"\nPageEnd\n");
        };
        const auto urls = [&](const QString &url, const QString &deactivate = {}) {
            const auto r = activation(url, deactivate);
            return r.ok() ? QString::fromStdString(r.program->activation.url + " " + r.program->activation.deactivateUrl) : "error: " + messages(r);
        };
        QCOMPARE(urls("HTTPS://H.Example.COM:8443/v1/activate?x=1#f", "auto"),
                 QString("https://h.example.com:8443/v1/activate?x=1#f https://h.example.com:8443/v1/deactivate?x=1#f"));
        QCOMPARE(urls("https://h/v1/%41ctivate"), QString("https://h/v1/%41ctivate "));
        QCOMPARE(urls("https://h/v1/a%2Fb/activate", "auto"), QString("https://h/v1/a%2Fb/activate https://h/v1/a%2Fb/deactivate"));
        QCOMPARE(urls("https://xn--bcher-kva.de/v1/activate"), QString("https://xn--bcher-kva.de/v1/activate "));
        QCOMPARE(urls("http://127.0.0.1:9/v1/activate", "http://localhost/x"), QString("http://127.0.0.1:9/v1/activate http://localhost/x"));
        for (const QString &bad : {QString::fromUtf8("https://b\xC3\xBC" "cher.de/v1/activate"), QString("https://h/v1/a b/activate"),
                                   QString("https://h/v1/activate?q=%zz"), QString("http://h/v1/activate"), QString("ftp://h/x"), QString("//h/v1/activate"),
                                   QString("https:///v1/activate")})
            QVERIFY2(urls(bad).contains("the activation URL must be https://"), qPrintable(bad + ": " + urls(bad)));
        QVERIFY(urls("https://h/v1/a b/activate", "auto").contains("/deactivate auto needs an activation URL ending in /activate"));
        QVERIFY(urls("https://h/v1/activate", "\"https://h/a b\"").contains("/deactivate must be an https URL"));
        QVERIFY(urls("https://h/v1/go", "auto").contains("/deactivate auto needs an activation URL ending in /activate"));
    }

    void irRoundTripsThroughJson()
    {
        const auto r = compile("Product \"p\"\nVersion \"1.0.0\"\nFunction f\n${If} $0 == 1\nDetailPrint \"x\"\n${EndIf}\nFunctionEnd\n"
                               "Section \"s\" ID /o\nCall f\nSectionEnd\n");
        QVERIFY2(r.ok(), qPrintable(messages(r)));
        const updraft::base::Json j = r.program->toJson();
        std::string err;
        const auto back = Program::parse(j.dump(4), &err);
        QVERIFY2(back, err.c_str());
        QVERIFY(back->toJson() == j);
        QCOMPARE(back->dump(), r.program->dump());
        updraft::base::Json bad = j;
        bad.set("format", 99);
        QVERIFY(!Program::fromJson(bad));
        // jump target out of range is rejected
        updraft::base::Json jf = j["functions"][0]["code"][0];
        jf.set("t", 99);
        updraft::base::Json code = j["functions"][0]["code"], f0 = j["functions"][0], fns = j["functions"], bad2 = j;
        updraft::base::Json::Array c = code.array(), fa = fns.array();
        c[0] = jf;
        f0.set("code", c);
        fa[0] = f0;
        bad2.set("functions", fa);
        QVERIFY(!Program::fromJson(bad2));
    }

    // Features an older setup must not skip raise the format; everything else stays readable by it.
    void formatIsRaisedOnlyForFeaturesThatMustNotBeSkipped()
    {
        const auto plain = compile("Product \"p\"\nVersion \"1.0.0\"\nSection \"s\"\nDetailPrint \"x\"\nSectionEnd\n");
        QVERIFY2(plain.ok(), qPrintable(messages(plain)));
        QCOMPARE(plain.program->toJson()["format"].asInt(), std::int64_t(1));
        const auto req = compile("Product \"p\"\nVersion \"1.0.0\"\nRequires diskspace 10MB\nSection \"s\"\nDetailPrint \"x\"\nSectionEnd\n");
        QVERIFY2(req.ok(), qPrintable(messages(req)));
        const updraft::base::Json j = req.program->toJson();
        QCOMPARE(j["format"].asInt(), std::int64_t(2));
        std::string err;
        QVERIFY2(Program::fromJson(j, &err), err.c_str());
        updraft::base::Json future = j;
        future.set("format", Program::kFormat + 1);
        QVERIFY(!Program::fromJson(future, &err));
        QVERIFY(err.find("unsupported script format") != std::string::npos);
    }
};

QTEST_GUILESS_MAIN(TstUdsCompile)
#include "tst_uds_compile.moc"
