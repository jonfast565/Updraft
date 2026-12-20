#include "../support/TestUtil.h"
#include "updraft/base/Regex.h"
#include "updraft/core/QtJson.h"
#include "updraft/uds/Compiler.h"

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QTemporaryDir>
#include "Test.h"
#include <QtCore>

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
public:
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
            REQUIRE_MESSAGE(got == want, qPrintable(ctx));
            if (want) REQUIRE_MESSAGE(QString::fromStdString(sn) == qn, qPrintable(ctx));
            else REQUIRE_MESSAGE(QString::fromStdString(sw) == qw, qPrintable(ctx + " " + qw + " vs " + QString::fromStdString(sw)));
        }
    }
    // Columns after non-ASCII text count UTF-16 units (an emoji is two), as the Qt compiler always did; editors and
    // the CLI's file:line:col depend on it.
    void columnsCountUtf16UnitsAfterNonAsciiText()
    {
        const auto r = compile(QString::fromUtf8("Section \"Main\"\n  DetailPrint \"Über 😀\" extra\nSectionEnd\n"));
        REQUIRE(!r.ok());
        REQUIRE_MESSAGE(messages(r).startsWith("/root/main.uds:2:"), qPrintable(messages(r)));
        const auto u = compile(QString::fromUtf8("Section \"Main\"\n  IntOp $0 \"é😀\" + $NOPE\nSectionEnd\n"));
        REQUIRE(!u.ok());
        UPDRAFT_COMPARE(messages(u).section('\n', 0, 0), QString("/root/main.uds:2:20: error: undefined variable $NOPE"));   // bytes would say 22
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
        REQUIRE_MESSAGE(r.ok(), qPrintable(messages(r)));
        UPDRAFT_COMPARE(r.program->name, std::string("has-a"));
        UPDRAFT_COMPARE(r.program->version, std::string("2.0.0"));
        UPDRAFT_COMPARE(r.program->product, std::string("on-linux"));
        const auto w = compile("!if \"${OS}\" == \"linux\"\nProduct \"p\"\n!else\nProduct \"q\"\n!endif\n", "windows-x64");
        UPDRAFT_COMPARE(w.program->product, std::string("q"));
    }

    void cliDefinesAndNesting()
    {
        const auto r = compile("!ifdef X\n!ifdef Y\nName \"xy\"\n!else\nName \"x\"\n!endif\n!else\nName \"none\"\n!endif\n",
                               "linux-x64", {}, {{"X", "1"}});
        REQUIRE(r.ok());
        UPDRAFT_COMPARE(r.program->name, std::string("x"));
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
        REQUIRE_MESSAGE(r.ok(), qPrintable(messages(r)));
        UPDRAFT_COMPARE(r.program->name, std::string("a ; not a comment"));
        UPDRAFT_COMPARE(r.program->version, std::string("1.0.0"));
        UPDRAFT_COMPARE(r.program->product, std::string("cont"));
    }

    void trailingBackslashInPathIsNotContinuation()
    {
        const auto r = compile("Name \"x\"\nInstallDir \"C:\\Program Files\\Acme\\\"\nProduct \"p\"\n");
        REQUIRE_MESSAGE(r.ok(), qPrintable(messages(r)));
        UPDRAFT_COMPARE(r.program->installDir, std::string("C:\\Program Files\\Acme\\"));
        UPDRAFT_COMPARE(r.program->product, std::string("p"));
    }

    void includes()
    {
        const QMap<QString, QByteArray> files = {{"/root/inc/a.uds", "!include \"b.uds\"\nName \"from-a\"\n"},
                                                 {"/root/inc/b.uds", "!define FROMB yes\n"}};
        const auto r = compile("!include \"inc/a.uds\"\nProduct \"${FROMB}\"\n", "linux-x64", {}, {}, files);
        REQUIRE_MESSAGE(r.ok(), qPrintable(messages(r)));
        UPDRAFT_COMPARE(r.program->name, std::string("from-a"));
        UPDRAFT_COMPARE(r.program->product, std::string("yes"));
    }

    void includeErrorsCarryChain()
    {
        const QMap<QString, QByteArray> files = {{"/root/inc/a.uds", "Version \"nope\"\n"}};
        const auto r = compile("\n!include \"inc/a.uds\"\n", "linux-x64", {}, {}, files);
        REQUIRE(!r.ok());
        UPDRAFT_COMPARE(r.diagnostics.front().file, std::string("/root/inc/a.uds"));
        UPDRAFT_COMPARE(r.diagnostics.front().line, 1);
        UPDRAFT_COMPARE(r.diagnostics.front().includedFrom, std::vector<std::string>{"/root/main.uds:2"});
    }

    void includeEscapesRootRefused()
    {
        const QMap<QString, QByteArray> files = {{"/etc/passwd", "x"}};
        const auto r = compile("!include \"../etc/passwd\"\n", "linux-x64", {}, {}, files);
        REQUIRE(!r.ok());
        REQUIRE(messages(r).contains("outside the include root"));
        CompileOptions o;
        const auto none = compileSource("m.uds", "!include \"x\"\n", o); // no root: includes disabled
        REQUIRE(messages(none).contains("not available"));
    }

    void includeCycle()
    {
        const QMap<QString, QByteArray> files = {{"/root/a.uds", "!include \"b.uds\"\n"}, {"/root/b.uds", "!include \"a.uds\"\n"}};
        const auto r = compile("!include \"a.uds\"\n", "linux-x64", {}, {}, files);
        REQUIRE(messages(r).contains("include cycle"));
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
        REQUIRE_MESSAGE(r.ok(), qPrintable(messages(r)));
        const auto &c = r.program->functions[0].code;
        UPDRAFT_COMPARE(c.size(), 2);
        UPDRAFT_COMPARE(c[0].args[0], QStringLiteral("x-y"));
        UPDRAFT_COMPARE(c[1].args[0], QStringLiteral("1-2"));
        REQUIRE(!compile("!insertmacro Nope\n").ok());
        REQUIRE(!compile("!macro M a\n!macroend\n!insertmacro M\n").ok());
        REQUIRE(!compile("!macro M a\nDetailPrint \"x\"\n").ok()); // no !macroend
    }

    void reservedDefineRejected() { REQUIRE(!compile("!define If 1\n").ok()); }

    void preprocessorErrors_data()
    {
        ::updraft::test::Rows::column("src");
        ::updraft::test::Rows::column("needle");
        ::updraft::test::Rows::newRow("else w/o if") << static_cast<QString>("!else\n") << static_cast<QString>("!else without !if");
        ::updraft::test::Rows::newRow("endif w/o if") << static_cast<QString>("!endif\n") << static_cast<QString>("!endif without !if");
        ::updraft::test::Rows::newRow("open if") << static_cast<QString>("!ifdef X\n") << static_cast<QString>("without matching !endif");
        ::updraft::test::Rows::newRow("unknown directive") << static_cast<QString>("!wat\n") << static_cast<QString>("unknown preprocessor directive");
        ::updraft::test::Rows::newRow("!error") << static_cast<QString>("!error \"boom\"\n") << static_cast<QString>("boom");
        ::updraft::test::Rows::newRow("unterminated quote") << static_cast<QString>("Name \"abc\n") << static_cast<QString>("unterminated string");
        ::updraft::test::Rows::newRow("unterminated comment") << static_cast<QString>("/* x\n") << static_cast<QString>("unterminated /*");
        ::updraft::test::Rows::newRow("recursive define") << static_cast<QString>("!define A ${A}\nName \"${A}\"\n") << static_cast<QString>("did not converge");
    }
    void preprocessorErrors()
    {
        UPDRAFT_FETCH(QString, src);
        UPDRAFT_FETCH(QString, needle);
        const auto r = compile(src);
        REQUIRE(!r.ok());
        REQUIRE_MESSAGE(messages(r).contains(needle), qPrintable(messages(r)));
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
        REQUIRE_MESSAGE(r.ok(), qPrintable(messages(r)));
        UPDRAFT_COMPARE(r.program->installDir, std::string("/specific"));
        UPDRAFT_COMPARE(r.program->execLevel, std::string("user"));
        UPDRAFT_COMPARE(r.program->pages.size(), std::size_t(2));
        UPDRAFT_COMPARE(r.program->pages[1].args, std::vector<std::string>({"/run", "$INSTDIR/x"}));
        UPDRAFT_COMPARE(r.program->vars, std::vector<std::string>({"A", "B"}));
        UPDRAFT_COMPARE(compile("InstallDir \"/generic\"\nInstallDir.windows \"w\"\n").program->installDir, std::string("/generic"));
    }

    // ---------- semantic errors ----------
    void semanticErrors_data()
    {
        ::updraft::test::Rows::column("src");
        ::updraft::test::Rows::column("needle");
        auto fn = [](const QString &body) { return "Function f\n" + body + "\nFunctionEnd\n"; };
        ::updraft::test::Rows::newRow("bad version") << static_cast<QString>("Version \"1.0\"\n") << static_cast<QString>("not a valid semantic version");
        ::updraft::test::Rows::newRow("mac bundle id") << static_cast<QString>("MacBundleId \"acme\"\n") << static_cast<QString>("MacBundleId must be reverse DNS");
        ::updraft::test::Rows::newRow("requires kind") << static_cast<QString>("Requires memory 4GB\n") << static_cast<QString>("unknown kind 'memory'");
        ::updraft::test::Rows::newRow("requires os") << static_cast<QString>("Requires os \"amiga\"\n") << static_cast<QString>("Requires os takes");
        ::updraft::test::Rows::newRow("requires size") << static_cast<QString>("Requires diskspace lots\n") << static_cast<QString>("one size such as 500MB");
        ::updraft::test::Rows::newRow("requires runtime unknown") << static_cast<QString>("Requires runtime java \"17\"\n") << static_cast<QString>("unknown runtime; give /detect");
        ::updraft::test::Rows::newRow("requires runtime version") << static_cast<QString>("Requires runtime vcredist-x64 \"new\"\n") << static_cast<QString>("is not a version");
        ::updraft::test::Rows::newRow("requires installer path") << static_cast<QString>("Requires runtime dotnet \"8.0\" /installer \"../x.exe\"\n") << static_cast<QString>("/installer must be a file in the payload");
        ::updraft::test::Rows::newRow("requires flag") << static_cast<QString>("Requires os \"linux\" /installer \"x\"\n") << static_cast<QString>("Requires os has no flag /installer");
        ::updraft::test::Rows::newRow("requires literal") << static_cast<QString>("Requires command \"$X\"\n") << static_cast<QString>("must be literal");
        ::updraft::test::Rows::newRow("requires check undefined") << static_cast<QString>("Requires check Nope\n") << static_cast<QString>("undefined validate function 'Nope'");
        ::updraft::test::Rows::newRow("requires check writes") << static_cast<QString>("Requires check C\nFunction C\n  CreateDirectory \"/tmp/x\"\nFunctionEnd\n") << static_cast<QString>("Requires check 'C' uses CreateDirectory");
        ::updraft::test::Rows::newRow("bad product") << static_cast<QString>("Product \"bad id\"\n") << static_cast<QString>("invalid product id");
        ::updraft::test::Rows::newRow("bad exec level") << static_cast<QString>("RequestExecutionLevel root\n") << static_cast<QString>("must be 'admin' or 'user'");
        ::updraft::test::Rows::newRow("bad page") << static_cast<QString>("Page bogus\n") << static_cast<QString>("unknown page type");
        ::updraft::test::Rows::newRow("/if unknown") << static_cast<QString>("Var A\nPage custom \"p\"\n  Field text A \"a\" /if NOPE\nPageEnd\n") << static_cast<QString>("/if needs a check field earlier on this page");
        ::updraft::test::Rows::newRow("/if not a check") << static_cast<QString>("Var A\nVar B\nPage custom \"p\"\n  Field text A \"a\"\n  Field text B \"b\" /if A\nPageEnd\n") << static_cast<QString>("/if needs a check field");
        ::updraft::test::Rows::newRow("/if later field") << static_cast<QString>("Var A\nVar B\nPage custom \"p\"\n  Field text B \"b\" /if A\n  Field check A \"a\"\nPageEnd\n") << static_cast<QString>("/if needs a check field earlier");
        ::updraft::test::Rows::newRow("cmd outside block") << static_cast<QString>("Delete \"x\"\n") << static_cast<QString>("must be inside a Section or Function");
        ::updraft::test::Rows::newRow("unknown cmd") << static_cast<QString>(fn("Frobnicate 1")) << static_cast<QString>("unknown command");
        ::updraft::test::Rows::newRow("undefined label") << static_cast<QString>(fn("Goto nowhere")) << static_cast<QString>("undefined label 'nowhere'");
        ::updraft::test::Rows::newRow("undefined function") << static_cast<QString>(fn("Call missing")) << static_cast<QString>("undefined function");
        ::updraft::test::Rows::newRow("undefined var") << static_cast<QString>(fn("DetailPrint \"$nope\"")) << static_cast<QString>("undefined variable $NOPE");
        ::updraft::test::Rows::newRow("out var undefined") << static_cast<QString>(fn("StrCpy $zzz 1")) << static_cast<QString>("undefined variable");
        ::updraft::test::Rows::newRow("out var not var") << static_cast<QString>(fn("StrCpy zzz 1")) << static_cast<QString>("must be a variable");
        ::updraft::test::Rows::newRow("readonly var") << static_cast<QString>(fn("StrCpy $PREV_VERSION 1")) << static_cast<QString>("read-only");
        ::updraft::test::Rows::newRow("bad escape") << static_cast<QString>(fn("DetailPrint \"a $\\q\"")) << static_cast<QString>("invalid escape");
        ::updraft::test::Rows::newRow("stray dollar") << static_cast<QString>(fn("DetailPrint \"cost $ 5\"")) << static_cast<QString>("stray '$'");
        ::updraft::test::Rows::newRow("too few args") << static_cast<QString>(fn("Delete")) << static_cast<QString>("expects 1 argument");
        ::updraft::test::Rows::newRow("too many args") << static_cast<QString>(fn("Delete a b")) << static_cast<QString>("expects 1 argument");
        ::updraft::test::Rows::newRow("messagebox no SD") << static_cast<QString>(fn("MessageBox MB_OK \"x\"")) << static_cast<QString>("requires /SD");
        ::updraft::test::Rows::newRow("messagebox bad type") << static_cast<QString>(fn("MessageBox MB_NOPE \"x\" /SD IDOK")) << static_cast<QString>("invalid MessageBox type");
        ::updraft::test::Rows::newRow("messagebox bad SD") << static_cast<QString>(fn("MessageBox MB_OK \"x\" /SD MAYBE")) << static_cast<QString>("invalid /SD");
        ::updraft::test::Rows::newRow("dup label") << static_cast<QString>(fn("a:\na:")) << static_cast<QString>("defined twice");
        ::updraft::test::Rows::newRow("unclosed if") << static_cast<QString>(fn("${If} 1 == $0")) << static_cast<QString>("unclosed");
        ::updraft::test::Rows::newRow("stray endif") << static_cast<QString>(fn("${EndIf}")) << static_cast<QString>("no matching opener");
        ::updraft::test::Rows::newRow("else twice") << static_cast<QString>(fn("${If} $0 == 1\n${Else}\n${Else}\n${EndIf}")) << static_cast<QString>("without ${If}");
        ::updraft::test::Rows::newRow("bad cond") << static_cast<QString>(fn("${If} $0 ==\n${EndIf}")) << static_cast<QString>("expected a condition");
        ::updraft::test::Rows::newRow("unknown ${}") << static_cast<QString>(fn("${Foo}")) << static_cast<QString>("undefined constant ${Foo}");
        ::updraft::test::Rows::newRow("bad version cond") << static_cast<QString>(fn("${If} \"abc\" V< \"1.0.0\"\n${EndIf}")) << static_cast<QString>("not a valid version");
        ::updraft::test::Rows::newRow("foreach non-var") << static_cast<QString>(fn("${ForEach} x 1 3\n${EndForEach}")) << static_cast<QString>("writable variable");
        ::updraft::test::Rows::newRow("section no end") << static_cast<QString>("Section \"a\"\n") << static_cast<QString>("Section without SectionEnd");
        ::updraft::test::Rows::newRow("function no end") << static_cast<QString>("Function f\n") << static_cast<QString>("Function without FunctionEnd");
        ::updraft::test::Rows::newRow("nested section") << static_cast<QString>("Section \"a\"\nSection \"b\"\nSectionEnd\nSectionEnd\n") << static_cast<QString>("inside another");
        ::updraft::test::Rows::newRow("dup section id") << static_cast<QString>("Section \"a\" X\nSectionEnd\nSection \"b\" X\nSectionEnd\n") << static_cast<QString>("duplicate section id");
        ::updraft::test::Rows::newRow("unknown callback") << static_cast<QString>("Function .onBogus\nFunctionEnd\n") << static_cast<QString>("unknown callback");
        ::updraft::test::Rows::newRow("dup function") << static_cast<QString>("Function f\nFunctionEnd\nFunction f\nFunctionEnd\n") << static_cast<QString>("defined twice");
        ::updraft::test::Rows::newRow("File with variable") << static_cast<QString>(fn("File \"$INSTDIR\\x\"")) << static_cast<QString>("literal paths");
        ::updraft::test::Rows::newRow("File traversal") << static_cast<QString>(fn("File \"..\\x\"")) << static_cast<QString>("stay inside");
        ::updraft::test::Rows::newRow("File absolute") << static_cast<QString>(fn("File \"/etc/passwd\"")) << static_cast<QString>("stay inside");
        ::updraft::test::Rows::newRow("flag needs value") << static_cast<QString>(fn("File /x")) << static_cast<QString>("needs a value");
        ::updraft::test::Rows::newRow("cmd outside after section") << static_cast<QString>("Section \"a\"\nSectionEnd\nDetailPrint \"x\"\n") << static_cast<QString>("must be inside");
    }
    void semanticErrors()
    {
        UPDRAFT_FETCH(QString, src);
        UPDRAFT_FETCH(QString, needle);
        const auto r = compile(src);
        REQUIRE_MESSAGE(!r.ok(), "expected a compile error");
        REQUIRE_MESSAGE(messages(r).contains(needle), qPrintable(QStringLiteral("wanted '%1' in:\n%2").arg(needle, messages(r))));
    }

    void diagnosticsHaveLocation()
    {
        const auto r = compile("Name \"x\"\n\n  Version \"nope\"\n");
        REQUIRE(!r.ok());
        const auto &d = r.diagnostics.front();
        UPDRAFT_COMPARE(d.file, std::string("/root/main.uds"));
        UPDRAFT_COMPARE(d.line, 3);
        UPDRAFT_COMPARE(d.col, 11); // column of the offending token (indent restored)
        REQUIRE(d.toString().starts_with("/root/main.uds:3:11: error:"));
    }

    // ---------- platform handling and folding ----------
    void platformOpRejected()
    {
        const QString s = "Function f\nChmod \"x\" 0755\nFunctionEnd\n";
        REQUIRE(compile(s, "linux-x64").ok());
        REQUIRE(compile(s, "macos-arm64").ok());
        const auto w = compile(s, "windows-x64");
        REQUIRE(!w.ok());
        REQUIRE(messages(w).contains("not supported on windows"));
        // behind a platform guard the same op is fine everywhere
        const QString g = "Function f\n${If} ${IsMacOS}\nChmod \"x\" 0755\n${EndIf}\nFunctionEnd\n";
        REQUIRE(compile(g, "windows-x64").ok());
        REQUIRE(compile(g, "windows-x64").program->functions[0].code.empty());
        const QString sfx = "Function f\nChmod.macos \"x\" 0755\nFunctionEnd\n";
        REQUIRE(compile(sfx, "windows-x64").ok());
        UPDRAFT_COMPARE(compile(sfx, "macos-x64").program->functions[0].code.size(), 1);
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
            REQUIRE_MESSAGE(r.ok(), qPrintable(messages(r)));
            const auto &c = r.program->functions[0].code;
            UPDRAFT_COMPARE(c.size(), 1);
            UPDRAFT_COMPARE(c[0].args[0], QString(expect));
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
        REQUIRE_MESSAGE(k.ok(), qPrintable(messages(k)));
        UPDRAFT_COMPARE(opsOf(k.program->functions[0].code), QStringList({"DetailPrint"}));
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
        REQUIRE_MESSAGE(r.ok(), qPrintable(messages(r)));
        const auto &c = r.program->functions[0].code;
        UPDRAFT_COMPARE(opsOf(c), QStringList({"__jf", "DetailPrint", "__jmp", "__jf", "DetailPrint", "__jmp", "DetailPrint", "DetailPrint"}));
        UPDRAFT_COMPARE(c[0].target, 3); // first test failed -> ElseIf test
        UPDRAFT_COMPARE(c[3].target, 6); // second test failed -> Else body
        UPDRAFT_COMPARE(c[2].target, 7); // end of first branch -> after the block
        UPDRAFT_COMPARE(c[5].target, 7);
        UPDRAFT_COMPARE(c[0].data["k"].asString(), std::string("cmp"));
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
        REQUIRE_MESSAGE(r.ok(), qPrintable(messages(r)));
        const auto &c = r.program->functions[0].code;
        UPDRAFT_COMPARE(opsOf(c), QStringList({"StrCpy", "__jf", "DetailPrint", "IntOp", "__jmp", "__jf", "IntOp", "__jmp", "StrCmp", "__jmp"}));
        UPDRAFT_COMPARE(c[1].target, 5);  // loop exit
        UPDRAFT_COMPARE(c[4].target, 1);  // back to test
        UPDRAFT_COMPARE(c[5].target, 8);
        UPDRAFT_COMPARE(c[7].target, 5);
        UPDRAFT_COMPARE(c[8].args[2], QStringLiteral("5")); // StrCmp label resolved to instruction index
        UPDRAFT_COMPARE(c[9].target, 5);
    }

    void nofailAndFlags()
    {
        const auto r = compile("Function f\nDelete \"x\" /nofail\nRMDir /r \"d\"\nExecWait \"cmd\" $0 /timeout 500\nFunctionEnd\n");
        REQUIRE_MESSAGE(r.ok(), qPrintable(messages(r)));
        const auto &c = r.program->functions[0].code;
        REQUIRE(c[0].nofail);
        UPDRAFT_COMPARE(c[1].flags.at("r"), std::vector<std::string>({"1"}));
        UPDRAFT_COMPARE(c[2].flags.at("timeout"), std::vector<std::string>({"500"}));
        UPDRAFT_COMPARE(c[2].args, std::vector<std::string>({"cmd", "0"}));
    }

    void absolutePosixPathIsNotAFlag()
    {
        const auto r = compile("Function f\nDelete /tmp/x\nCreateDirectory /opt\nFunctionEnd\n");
        REQUIRE_MESSAGE(r.ok(), qPrintable(messages(r)));
        UPDRAFT_COMPARE(r.program->functions[0].code[0].args[0], QStringLiteral("/tmp/x"));
        UPDRAFT_COMPARE(r.program->functions[0].code[1].args[0], QStringLiteral("/opt"));
    }

    // ---------- wizard branding ----------
    void wizardBranding()
    {
        QTemporaryDir d;
        QDir(d.path()).mkpath("art");
        for (const char *f : {"art/logo.png", "art/side.jpg"}) {
            QFile file(QDir(d.path()).filePath(QLatin1String(f)));
            REQUIRE(file.open(QIODevice::WriteOnly));
            file.write("img");
        }
        const QString src = "WizardIcon \"art/logo.png\"\nWizardImage \"art/./side.jpg\"\nWizardColor \"#0f766e\"\n";
        const auto r = compile(src, "linux-x64", d.path());
        REQUIRE_MESSAGE(r.ok(), qPrintable(messages(r)));
        UPDRAFT_COMPARE(r.program->wizardIcon, std::string("art/logo.png"));
        UPDRAFT_COMPARE(r.program->wizardImage, std::string("art/side.jpg"));
        UPDRAFT_COMPARE(r.program->wizardColor, std::string("#0F766E"));
        const auto back = Program::fromJson(r.program->toJson());
        REQUIRE(back);
        UPDRAFT_COMPARE(back->wizardIcon, r.program->wizardIcon);
        UPDRAFT_COMPARE(back->wizardImage, r.program->wizardImage);
        UPDRAFT_COMPARE(back->wizardColor, r.program->wizardColor);
        // unbranded scripts keep their compiled form: no "wizard" key
        REQUIRE(!compile("Name \"x\"\n").program->toJson().contains("wizard"));
        // a per-OS line only counts on that OS
        REQUIRE(compile("WizardColor.windows \"#112233\"\n").program->wizardColor.empty());

        const auto bad = [&](const QString &line, const QString &needle) {
            const auto e = compile(line + "\n", "linux-x64", d.path());
            return !e.ok() && messages(e).contains(needle) ? QString() : messages(e);
        };
        UPDRAFT_COMPARE(bad("WizardColor \"teal\"", "must be a colour"), QString());
        UPDRAFT_COMPARE(bad("WizardColor \"#12345\"", "must be a colour"), QString());
        UPDRAFT_COMPARE(bad("WizardIcon \"/etc/logo.png\"", "stay inside"), QString());
        UPDRAFT_COMPARE(bad("WizardIcon \"../logo.png\"", "stay inside"), QString());
        UPDRAFT_COMPARE(bad("WizardImage \"$INSTDIR/x.png\"", "literal path"), QString());
        UPDRAFT_COMPARE(bad("WizardImage \"art/side.gif\"", "must be a .png"), QString());
        UPDRAFT_COMPARE(bad("WizardIcon \"art/missing.png\"", "not a file in the payload"), QString());
        UPDRAFT_COMPARE(bad("WizardIcon", "expects 1 argument"), QString());
        UPDRAFT_COMPARE(bad("Section \"a\"\nWizardColor \"#000000\"\nSectionEnd", "only allowed outside"), QString());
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
            REQUIRE(f.open(QIODevice::WriteOnly));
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

        UPDRAFT_COMPARE(dests(entries("File \"*.txt\"")), QStringList({"a.txt", "b.txt"}));
        UPDRAFT_COMPARE(dests(entries("File \"bin/app\"")), QStringList({"app"})); // dir part is not kept without /r
        UPDRAFT_COMPARE(dests(entries("File /r /x \"*.tmp\" \"bin\"")), QStringList({"dir:bin", "bin/app", "dir:bin/lib", "bin/lib/x.dat"}));
        UPDRAFT_COMPARE(dests(entries("File /r \"bin\\*\"")), QStringList({"app", "dir:lib", "lib/x.dat", "skip.tmp"}));
        UPDRAFT_COMPARE(dests(entries("File /oname=sub/renamed.txt \"a.txt\"")), QStringList({"sub/renamed.txt"}));
        UPDRAFT_COMPARE(dests(entries("File /r \"empty\"")), QStringList({"dir:empty", "dir:empty/sub"}));

        const auto app = entries("File \"bin/app\"")[0].toObject();
        UPDRAFT_COMPARE(app["size"].toInt(), 1);
        UPDRAFT_COMPARE(app["sha256"].toString(), QStringLiteral("559aead08264d5795d3909718cdd05abd49572e84fe55590eef31a88a08fdffd"));
        UPDRAFT_COMPARE(app["src"].toString(), QStringLiteral("bin/app"));
#ifndef Q_OS_WIN
        UPDRAFT_COMPARE(app["mode"].toInt(), 0755);
        UPDRAFT_COMPARE(entries("File \"a.txt\"")[0].toObject()["mode"].toInt(), 0644);
#endif
        REQUIRE(entries("File \"nothing*\"")[0].toObject().contains("error"));
        REQUIRE(entries("File /oname=x \"*.txt\"")[0].toObject()["error"].toString().contains("exactly one"));
        REQUIRE(entries("File \"bin\"")[0].toObject().contains("error")); // directory without /r matches nothing
        // duplicate destination from two patterns
        REQUIRE(entries("File \"a.txt\" \"a.txt\"")[0].toObject()["error"].toString().contains("same destination"));
        // without a payload dir nothing is resolved (lint)
        REQUIRE(compile(body.arg("File \"anything\""), "linux-x64").ok());
        // dead code is never resolved
        REQUIRE(compile(body.arg("${If} ${IsWindows}\nFile \"missing\"\n${EndIf}"), "linux-x64", d.path()).ok());
#ifndef Q_OS_WIN
        REQUIRE(QFile::link(root.filePath("a.txt"), root.filePath("lnk.txt")));
        REQUIRE(entries("File \"lnk.txt\"")[0].toObject()["error"].toString().contains("symlink"));
#endif
    }

    void lintCoversAllPlatforms()
    {
        const QString src = "Function f\n${If} ${IsMacOS}\nChmod \"x\" 1\n${EndIf}\n${If} ${IsWindows}\nFrobnicate\n${EndIf}\nFunctionEnd\n";
        CompileOptions o;
        const auto d = lintSource("m.uds", src.toUtf8(), o);
        REQUIRE(hasErrors(d));
        REQUIRE_MESSAGE(d.size() == 1, qPrintable(QString::number(d.size()) + ": " + (d.empty() ? QString() : QString::fromStdString(d[0].toString() + " | " + d.back().toString())))); // dead-branch Chmod is fine; unknown command reported once
        REQUIRE(d[0].message.find("unknown command") != std::string::npos);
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
        UPDRAFT_COMPARE(urls("HTTPS://H.Example.COM:8443/v1/activate?x=1#f", "auto"), QString("https://h.example.com:8443/v1/activate?x=1#f https://h.example.com:8443/v1/deactivate?x=1#f"));
        UPDRAFT_COMPARE(urls("https://h/v1/%41ctivate"), QString("https://h/v1/%41ctivate "));
        UPDRAFT_COMPARE(urls("https://h/v1/a%2Fb/activate", "auto"), QString("https://h/v1/a%2Fb/activate https://h/v1/a%2Fb/deactivate"));
        UPDRAFT_COMPARE(urls("https://xn--bcher-kva.de/v1/activate"), QString("https://xn--bcher-kva.de/v1/activate "));
        UPDRAFT_COMPARE(urls("http://127.0.0.1:9/v1/activate", "http://localhost/x"), QString("http://127.0.0.1:9/v1/activate http://localhost/x"));
        for (const QString &bad : {QString::fromUtf8("https://b\xC3\xBC" "cher.de/v1/activate"), QString("https://h/v1/a b/activate"),
                                   QString("https://h/v1/activate?q=%zz"), QString("http://h/v1/activate"), QString("ftp://h/x"), QString("//h/v1/activate"),
                                   QString("https:///v1/activate")})
            REQUIRE_MESSAGE(urls(bad).contains("the activation URL must be https://"), qPrintable(bad + ": " + urls(bad)));
        REQUIRE(urls("https://h/v1/a b/activate", "auto").contains("/deactivate auto needs an activation URL ending in /activate"));
        REQUIRE(urls("https://h/v1/activate", "\"https://h/a b\"").contains("/deactivate must be an https URL"));
        REQUIRE(urls("https://h/v1/go", "auto").contains("/deactivate auto needs an activation URL ending in /activate"));
    }

    void irRoundTripsThroughJson()
    {
        const auto r = compile("Product \"p\"\nVersion \"1.0.0\"\nFunction f\n${If} $0 == 1\nDetailPrint \"x\"\n${EndIf}\nFunctionEnd\n"
                               "Section \"s\" ID /o\nCall f\nSectionEnd\n");
        REQUIRE_MESSAGE(r.ok(), qPrintable(messages(r)));
        const updraft::base::Json j = r.program->toJson();
        std::string err;
        const auto back = Program::parse(j.dump(4), &err);
        REQUIRE_MESSAGE(back, err.c_str());
        REQUIRE(back->toJson() == j);
        UPDRAFT_COMPARE(back->dump(), r.program->dump());
        updraft::base::Json bad = j;
        bad.set("format", 99);
        REQUIRE(!Program::fromJson(bad));
        // jump target out of range is rejected
        updraft::base::Json jf = j["functions"][0]["code"][0];
        jf.set("t", 99);
        updraft::base::Json code = j["functions"][0]["code"], f0 = j["functions"][0], fns = j["functions"], bad2 = j;
        updraft::base::Json::Array c = code.array(), fa = fns.array();
        c[0] = jf;
        f0.set("code", c);
        fa[0] = f0;
        bad2.set("functions", fa);
        REQUIRE(!Program::fromJson(bad2));
    }

    // Features an older setup must not skip raise the format; everything else stays readable by it.
    void formatIsRaisedOnlyForFeaturesThatMustNotBeSkipped()
    {
        const auto plain = compile("Product \"p\"\nVersion \"1.0.0\"\nSection \"s\"\nDetailPrint \"x\"\nSectionEnd\n");
        REQUIRE_MESSAGE(plain.ok(), qPrintable(messages(plain)));
        UPDRAFT_COMPARE(plain.program->toJson()["format"].asInt(), std::int64_t(1));
        const auto req = compile("Product \"p\"\nVersion \"1.0.0\"\nRequires diskspace 10MB\nSection \"s\"\nDetailPrint \"x\"\nSectionEnd\n");
        REQUIRE_MESSAGE(req.ok(), qPrintable(messages(req)));
        const updraft::base::Json j = req.program->toJson();
        UPDRAFT_COMPARE(j["format"].asInt(), std::int64_t(2));
        std::string err;
        REQUIRE_MESSAGE(Program::fromJson(j, &err), err.c_str());
        updraft::base::Json future = j;
        future.set("format", Program::kFormat + 1);
        REQUIRE(!Program::fromJson(future, &err));
        REQUIRE(err.find("unsupported script format") != std::string::npos);
    }
};

UPDRAFT_CASE(TstUdsCompile, validateFieldMatchesQt)
UPDRAFT_CASE(TstUdsCompile, columnsCountUtf16UnitsAfterNonAsciiText)
UPDRAFT_CASE(TstUdsCompile, definesAndConditionals)
UPDRAFT_CASE(TstUdsCompile, cliDefinesAndNesting)
UPDRAFT_CASE(TstUdsCompile, commentsContinuationBomCrlf)
UPDRAFT_CASE(TstUdsCompile, trailingBackslashInPathIsNotContinuation)
UPDRAFT_CASE(TstUdsCompile, includes)
UPDRAFT_CASE(TstUdsCompile, includeErrorsCarryChain)
UPDRAFT_CASE(TstUdsCompile, includeEscapesRootRefused)
UPDRAFT_CASE(TstUdsCompile, includeCycle)
UPDRAFT_CASE(TstUdsCompile, macros)
UPDRAFT_CASE(TstUdsCompile, reservedDefineRejected)
UPDRAFT_DATA_CASE(TstUdsCompile, preprocessorErrors)
UPDRAFT_CASE(TstUdsCompile, header)
UPDRAFT_DATA_CASE(TstUdsCompile, semanticErrors)
UPDRAFT_CASE(TstUdsCompile, diagnosticsHaveLocation)
UPDRAFT_CASE(TstUdsCompile, platformOpRejected)
UPDRAFT_CASE(TstUdsCompile, constantFoldingRemovesDeadBranches)
UPDRAFT_CASE(TstUdsCompile, dynamicBranchesLowerToJumps)
UPDRAFT_CASE(TstUdsCompile, loopsAndLabelsLower)
UPDRAFT_CASE(TstUdsCompile, nofailAndFlags)
UPDRAFT_CASE(TstUdsCompile, absolutePosixPathIsNotAFlag)
UPDRAFT_CASE(TstUdsCompile, wizardBranding)
UPDRAFT_CASE(TstUdsCompile, fileResolution)
UPDRAFT_CASE(TstUdsCompile, lintCoversAllPlatforms)
UPDRAFT_CASE(TstUdsCompile, activationUrlsAreReadStrictly)
UPDRAFT_CASE(TstUdsCompile, irRoundTripsThroughJson)
UPDRAFT_CASE(TstUdsCompile, formatIsRaisedOnlyForFeaturesThatMustNotBeSkipped)
