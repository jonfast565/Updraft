#include "support/Dir.h"
#include "support/File.h"
#include "support/JsonOps.h"
#include "support/ListOps.h"
#include "support/Rows.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/TextOps.h"
#include "updraft/base/Regex.h"
#include "updraft/base/Text.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/CompileResult.h"
#include "updraft/uds/Target.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

using namespace updraft::uds;

namespace
{

CompileResult compile(const std::string& src, const std::string& target = "linux-x64", const std::string& payload = {},
                      const std::map<std::string, std::string>& defines = {},
                      const std::map<std::string, std::string>& files = {})
{
    CompileOptions o;
    o.target = *Target::parse(target);
    o.payloadDir = payload;
    o.defines = defines;

    if (!files.empty())
    {
        o.includeRoot = "/root";
        o.readFile = [files](const std::string& p) -> std::optional<std::string>
        {
            const auto it = files.find(p);

            if (it == files.cend())
            {
                return std::nullopt;
            }

            return it->second;
        };
    }

    return compileSource("/root/main.uds", src, o);
}

std::vector<std::string> opsOf(const std::vector<Instr>& c)
{
    std::vector<std::string> l;

    for (const Instr& i : c)
    {
        ::updraft::test::ListOps::append(l, { i.op });
    }

    return l;
}

std::string messages(const CompileResult& r)
{
    std::vector<std::string> l;

    for (const auto& d : r.diagnostics)
    {
        ::updraft::test::ListOps::append(l, { d.toString() });
    }

    return ::updraft::base::Text::join(l, std::string(1, '\n'));
}

}

namespace reference
{

// validateField as it was in Qt types, kept to check the std version against.

} // namespace reference

class TstUdsCompile
{
public:
    // Columns after non-ASCII text count UTF-16 units (an emoji is two), as the Qt compiler always did; editors and
    // the CLI's file:line:col depend on it.
    void columnsCountUtf16UnitsAfterNonAsciiText()
    {
        const auto r = compile(std::string("Section \"Main\"\n  DetailPrint \"Über 😀\" extra\nSectionEnd\n"));
        REQUIRE(!r.ok());
        REQUIRE_MESSAGE(messages(r).starts_with("/root/main.uds:2:"), (messages(r)).c_str());
        const auto u = compile(std::string("Section \"Main\"\n  IntOp $0 \"é😀\" + $NOPE\nSectionEnd\n"));
        REQUIRE(!u.ok());
        UPDRAFT_COMPARE(::updraft::test::TextOps::section(messages(u), '\n', 0, 0),
                        std::string("/root/main.uds:2:20: error: undefined variable $NOPE")); // bytes would say 22
    }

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
        REQUIRE_MESSAGE(r.ok(), (messages(r)).c_str());
        UPDRAFT_COMPARE(r.program->name, std::string("has-a"));
        UPDRAFT_COMPARE(r.program->version, std::string("2.0.0"));
        UPDRAFT_COMPARE(r.program->product, std::string("on-linux"));
        const auto w =
            compile("!if \"${OS}\" == \"linux\"\nProduct \"p\"\n!else\nProduct \"q\"\n!endif\n", "windows-x64");
        UPDRAFT_COMPARE(w.program->product, std::string("q"));
    }

    void cliDefinesAndNesting()
    {
        const auto r =
            compile("!ifdef X\n!ifdef Y\nName \"xy\"\n!else\nName \"x\"\n!endif\n!else\nName \"none\"\n!endif\n",
                    "linux-x64", {}, { { "X", "1" } });
        REQUIRE(r.ok());
        UPDRAFT_COMPARE(r.program->name, std::string("x"));
    }

    void commentsContinuationBomCrlf()
    {
        const std::string src = std::string("\xEF\xBB\xBF") + "Name \"a ; not a comment\" ; real comment\r\n"
                                                              "/* block\r\n comment */ Version \"1.0.0\"\r\n"
                                                              "# hash comment\r\n"
                                                              "Product \\\r\n  \"cont\"\r\n";
        CompileOptions o;
        o.target = *Target::parse("linux-x64");
        const auto r = compileSource("m.uds", src, o);
        REQUIRE_MESSAGE(r.ok(), (messages(r)).c_str());
        UPDRAFT_COMPARE(r.program->name, std::string("a ; not a comment"));
        UPDRAFT_COMPARE(r.program->version, std::string("1.0.0"));
        UPDRAFT_COMPARE(r.program->product, std::string("cont"));
    }

    void trailingBackslashInPathIsNotContinuation()
    {
        const auto r = compile("Name \"x\"\nInstallDir \"C:\\Program Files\\Acme\\\"\nProduct \"p\"\n");
        REQUIRE_MESSAGE(r.ok(), (messages(r)).c_str());
        UPDRAFT_COMPARE(r.program->installDir, std::string("C:\\Program Files\\Acme\\"));
        UPDRAFT_COMPARE(r.program->product, std::string("p"));
    }

    void includes()
    {
        const std::map<std::string, std::string> files =
        {
            {
                "/root/inc/a.uds",
                "!include \"b.uds\"\nName \"from-a\"\n"
            },
            {
                "/root/inc/b.uds",
                "!define FROMB yes\n"
            }
        };

        const auto r = compile("!include \"inc/a.uds\"\nProduct \"${FROMB}\"\n", "linux-x64", {}, {}, files);
        REQUIRE_MESSAGE(r.ok(), (messages(r)).c_str());
        UPDRAFT_COMPARE(r.program->name, std::string("from-a"));
        UPDRAFT_COMPARE(r.program->product, std::string("yes"));
    }

    void includeErrorsCarryChain()
    {
        const std::map<std::string, std::string> files =
        {
            {
                "/root/inc/a.uds",
                "Version \"nope\"\n"
            }
        };

        const auto r = compile("\n!include \"inc/a.uds\"\n", "linux-x64", {}, {}, files);
        REQUIRE(!r.ok());
        UPDRAFT_COMPARE(r.diagnostics.front().file, std::string("/root/inc/a.uds"));
        UPDRAFT_COMPARE(r.diagnostics.front().line, 1);
        UPDRAFT_COMPARE(r.diagnostics.front().includedFrom, std::vector<std::string>{ "/root/main.uds:2" });
    }

    void includeEscapesRootRefused()
    {
        const std::map<std::string, std::string> files =
        {
            {
                "/etc/passwd",
                "x"
            }
        };

        const auto r = compile("!include \"../etc/passwd\"\n", "linux-x64", {}, {}, files);
        REQUIRE(!r.ok());
        REQUIRE(::updraft::base::Text::contains(messages(r), "outside the include root"));
        CompileOptions o;
        const auto none = compileSource("m.uds", "!include \"x\"\n", o); // no root: includes disabled
        REQUIRE(::updraft::base::Text::contains(messages(none), "not available"));
    }

    void includeCycle()
    {
        const std::map<std::string, std::string> files =
        {
            {
                "/root/a.uds",
                "!include \"b.uds\"\n"
            },
            {
                "/root/b.uds",
                "!include \"a.uds\"\n"
            }
        };

        const auto r = compile("!include \"a.uds\"\n", "linux-x64", {}, {}, files);
        REQUIRE(::updraft::base::Text::contains(messages(r), "include cycle"));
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
        REQUIRE_MESSAGE(r.ok(), (messages(r)).c_str());
        const auto& c = r.program->functions[0].code;
        UPDRAFT_COMPARE(c.size(), 2);
        UPDRAFT_COMPARE(c[0].args[0], std::string("x-y"));
        UPDRAFT_COMPARE(c[1].args[0], std::string("1-2"));
        REQUIRE(!compile("!insertmacro Nope\n").ok());
        REQUIRE(!compile("!macro M a\n!macroend\n!insertmacro M\n").ok());
        REQUIRE(!compile("!macro M a\nDetailPrint \"x\"\n").ok()); // no !macroend
    }

    void reservedDefineRefused() { REQUIRE(!compile("!define If 1\n").ok()); }

    void preprocessorErrors_data()
    {
        ::updraft::test::Rows::column("src");
        ::updraft::test::Rows::column("needle");
        ::updraft::test::Rows::newRow("else w/o if")
            << static_cast<std::string>("!else\n") << static_cast<std::string>("!else without !if");
        ::updraft::test::Rows::newRow("endif w/o if")
            << static_cast<std::string>("!endif\n") << static_cast<std::string>("!endif without !if");
        ::updraft::test::Rows::newRow("open if")
            << static_cast<std::string>("!ifdef X\n") << static_cast<std::string>("without matching !endif");
        ::updraft::test::Rows::newRow("unknown directive")
            << static_cast<std::string>("!wat\n") << static_cast<std::string>("unknown preprocessor directive");
        ::updraft::test::Rows::newRow("!error")
            << static_cast<std::string>("!error \"boom\"\n") << static_cast<std::string>("boom");
        ::updraft::test::Rows::newRow("unterminated quote")
            << static_cast<std::string>("Name \"abc\n") << static_cast<std::string>("unterminated string");
        ::updraft::test::Rows::newRow("unterminated comment")
            << static_cast<std::string>("/* x\n") << static_cast<std::string>("unterminated /*");
        ::updraft::test::Rows::newRow("recursive define") << static_cast<std::string>("!define A ${A}\nName \"${A}\"\n")
                                                          << static_cast<std::string>("did not converge");
    }

    void preprocessorErrors()
    {
        UPDRAFT_FETCH(std::string, src);
        UPDRAFT_FETCH(std::string, needle);
        const auto r = compile(src);
        REQUIRE(!r.ok());
        REQUIRE_MESSAGE(::updraft::base::Text::contains(messages(r), needle), (messages(r)).c_str());
    }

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
        REQUIRE_MESSAGE(r.ok(), (messages(r)).c_str());
        UPDRAFT_COMPARE(r.program->installDir, std::string("/specific"));
        UPDRAFT_COMPARE(r.program->execLevel, std::string("user"));
        UPDRAFT_COMPARE(r.program->pages.size(), std::size_t(2));
        UPDRAFT_COMPARE(r.program->pages[1].args, std::vector<std::string>({ "/run", "$INSTDIR/x" }));
        UPDRAFT_COMPARE(r.program->vars, std::vector<std::string>({ "A", "B" }));
        UPDRAFT_COMPARE(compile("InstallDir \"/generic\"\nInstallDir.windows \"w\"\n").program->installDir,
                        std::string("/generic"));
    }

    void semanticErrors_data()
    {
        ::updraft::test::Rows::column("src");
        ::updraft::test::Rows::column("needle");
        auto fn = [](const std::string& body)
        {
            return "Function f\n" + body + "\nFunctionEnd\n";
        };

        ::updraft::test::Rows::newRow("bad version") << static_cast<std::string>("Version \"1.0\"\n")
                                                     << static_cast<std::string>("not a valid semantic version");
        ::updraft::test::Rows::newRow("mac bundle id") << static_cast<std::string>("MacBundleId \"acme\"\n")
                                                       << static_cast<std::string>("MacBundleId must be reverse DNS");
        ::updraft::test::Rows::newRow("requires kind")
            << static_cast<std::string>("Requires gpu 4GB\n") << static_cast<std::string>("unknown kind 'gpu'");
        ::updraft::test::Rows::newRow("requires memory") << static_cast<std::string>("Requires memory lots\n")
                                                         << static_cast<std::string>("Requires memory takes one size");
        ::updraft::test::Rows::newRow("requires os")
            << static_cast<std::string>("Requires os \"amiga\"\n") << static_cast<std::string>("Requires os takes");
        ::updraft::test::Rows::newRow("requires size") << static_cast<std::string>("Requires diskspace lots\n")
                                                       << static_cast<std::string>("one size such as 500MB");
        ::updraft::test::Rows::newRow("requires runtime unknown")
            << static_cast<std::string>("Requires runtime java \"17\"\n")
            << static_cast<std::string>("unknown runtime; give /detect");
        ::updraft::test::Rows::newRow("requires runtime version")
            << static_cast<std::string>("Requires runtime vcredist-x64 \"new\"\n")
            << static_cast<std::string>("is not a version");
        ::updraft::test::Rows::newRow("requires installer path")
            << static_cast<std::string>("Requires runtime dotnet \"8.0\" /installer \"../x.exe\"\n")
            << static_cast<std::string>("/installer must be a file in the payload");
        ::updraft::test::Rows::newRow("requires flag")
            << static_cast<std::string>("Requires os \"linux\" /installer \"x\"\n")
            << static_cast<std::string>("Requires os has no flag /installer");
        ::updraft::test::Rows::newRow("requires literal")
            << static_cast<std::string>("Requires command \"$X\"\n") << static_cast<std::string>("must be literal");
        ::updraft::test::Rows::newRow("requires check undefined")
            << static_cast<std::string>("Requires check Nope\n")
            << static_cast<std::string>("undefined validate function 'Nope'");
        ::updraft::test::Rows::newRow("requires check writes")
            << static_cast<std::string>("Requires check C\nFunction C\n  CreateDirectory \"/tmp/x\"\nFunctionEnd\n")
            << static_cast<std::string>("Requires check 'C' uses CreateDirectory");
        ::updraft::test::Rows::newRow("bad product")
            << static_cast<std::string>("Product \"bad id\"\n") << static_cast<std::string>("invalid product id");
        ::updraft::test::Rows::newRow("bad exec level") << static_cast<std::string>("RequestExecutionLevel root\n")
                                                        << static_cast<std::string>("must be 'admin' or 'user'");
        ::updraft::test::Rows::newRow("bad page")
            << static_cast<std::string>("Page bogus\n") << static_cast<std::string>("unknown page type");
        ::updraft::test::Rows::newRow("/if unknown")
            << static_cast<std::string>("Var A\nPage custom \"p\"\n  Field text A \"a\" /if NOPE\nPageEnd\n")
            << static_cast<std::string>("/if needs a check field earlier on this page");
        ::updraft::test::Rows::newRow("/if not a check")
            << static_cast<std::string>(
                   "Var A\nVar B\nPage custom \"p\"\n  Field text A \"a\"\n  Field text B \"b\" /if A\nPageEnd\n")
            << static_cast<std::string>("/if needs a check field");
        ::updraft::test::Rows::newRow("/if later field")
            << static_cast<std::string>(
                   "Var A\nVar B\nPage custom \"p\"\n  Field text B \"b\" /if A\n  Field check A \"a\"\nPageEnd\n")
            << static_cast<std::string>("/if needs a check field earlier");
        ::updraft::test::Rows::newRow("cmd outside block")
            << static_cast<std::string>("Delete \"x\"\n")
            << static_cast<std::string>("must be inside a Section or Function");
        ::updraft::test::Rows::newRow("unknown cmd")
            << static_cast<std::string>(fn("Frobnicate 1")) << static_cast<std::string>("unknown command");
        ::updraft::test::Rows::newRow("undefined label")
            << static_cast<std::string>(fn("Goto nowhere")) << static_cast<std::string>("undefined label 'nowhere'");
        ::updraft::test::Rows::newRow("undefined function")
            << static_cast<std::string>(fn("Call missing")) << static_cast<std::string>("undefined function");
        ::updraft::test::Rows::newRow("undefined var") << static_cast<std::string>(fn("DetailPrint \"$nope\""))
                                                       << static_cast<std::string>("undefined variable $NOPE");
        ::updraft::test::Rows::newRow("out var undefined")
            << static_cast<std::string>(fn("StrCpy $zzz 1")) << static_cast<std::string>("undefined variable");
        ::updraft::test::Rows::newRow("out var not var")
            << static_cast<std::string>(fn("StrCpy zzz 1")) << static_cast<std::string>("must be a variable");
        ::updraft::test::Rows::newRow("readonly var")
            << static_cast<std::string>(fn("StrCpy $PREV_VERSION 1")) << static_cast<std::string>("read-only");
        ::updraft::test::Rows::newRow("bad escape")
            << static_cast<std::string>(fn("DetailPrint \"a $\\q\"")) << static_cast<std::string>("invalid escape");
        ::updraft::test::Rows::newRow("stray dollar")
            << static_cast<std::string>(fn("DetailPrint \"cost $ 5\"")) << static_cast<std::string>("stray '$'");
        ::updraft::test::Rows::newRow("too few args")
            << static_cast<std::string>(fn("Delete")) << static_cast<std::string>("expects 1 argument");
        ::updraft::test::Rows::newRow("too many args")
            << static_cast<std::string>(fn("Delete a b")) << static_cast<std::string>("expects 1 argument");
        ::updraft::test::Rows::newRow("messagebox no SD")
            << static_cast<std::string>(fn("MessageBox MB_OK \"x\"")) << static_cast<std::string>("requires /SD");
        ::updraft::test::Rows::newRow("messagebox bad type")
            << static_cast<std::string>(fn("MessageBox MB_NOPE \"x\" /SD IDOK"))
            << static_cast<std::string>("invalid MessageBox type");
        ::updraft::test::Rows::newRow("messagebox bad SD")
            << static_cast<std::string>(fn("MessageBox MB_OK \"x\" /SD MAYBE"))
            << static_cast<std::string>("invalid /SD");
        ::updraft::test::Rows::newRow("dup label")
            << static_cast<std::string>(fn("a:\na:")) << static_cast<std::string>("defined twice");
        ::updraft::test::Rows::newRow("unclosed if")
            << static_cast<std::string>(fn("${If} 1 == $0")) << static_cast<std::string>("unclosed");
        ::updraft::test::Rows::newRow("stray endif")
            << static_cast<std::string>(fn("${EndIf}")) << static_cast<std::string>("no matching opener");
        ::updraft::test::Rows::newRow("else twice")
            << static_cast<std::string>(fn("${If} $0 == 1\n${Else}\n${Else}\n${EndIf}"))
            << static_cast<std::string>("without ${If}");
        ::updraft::test::Rows::newRow("bad cond") << static_cast<std::string>(fn("${If} $0 ==\n${EndIf}"))
                                                  << static_cast<std::string>("expected a condition");
        ::updraft::test::Rows::newRow("unknown ${}")
            << static_cast<std::string>(fn("${Foo}")) << static_cast<std::string>("undefined constant ${Foo}");
        ::updraft::test::Rows::newRow("bad version cond")
            << static_cast<std::string>(fn("${If} \"abc\" V< \"1.0.0\"\n${EndIf}"))
            << static_cast<std::string>("not a valid version");
        ::updraft::test::Rows::newRow("foreach non-var")
            << static_cast<std::string>(fn("${ForEach} x 1 3\n${EndForEach}"))
            << static_cast<std::string>("writable variable");
        ::updraft::test::Rows::newRow("section no end")
            << static_cast<std::string>("Section \"a\"\n") << static_cast<std::string>("Section without SectionEnd");
        ::updraft::test::Rows::newRow("function no end")
            << static_cast<std::string>("Function f\n") << static_cast<std::string>("Function without FunctionEnd");
        ::updraft::test::Rows::newRow("nested section")
            << static_cast<std::string>("Section \"a\"\nSection \"b\"\nSectionEnd\nSectionEnd\n")
            << static_cast<std::string>("inside another");
        ::updraft::test::Rows::newRow("dup section id")
            << static_cast<std::string>("Section \"a\" X\nSectionEnd\nSection \"b\" X\nSectionEnd\n")
            << static_cast<std::string>("duplicate section id");
        ::updraft::test::Rows::newRow("unknown callback")
            << static_cast<std::string>("Function .onBogus\nFunctionEnd\n")
            << static_cast<std::string>("unknown callback");
        ::updraft::test::Rows::newRow("dup function")
            << static_cast<std::string>("Function f\nFunctionEnd\nFunction f\nFunctionEnd\n")
            << static_cast<std::string>("defined twice");
        ::updraft::test::Rows::newRow("File with variable")
            << static_cast<std::string>(fn("File \"$INSTDIR\\x\"")) << static_cast<std::string>("literal paths");
        ::updraft::test::Rows::newRow("File traversal")
            << static_cast<std::string>(fn("File \"..\\x\"")) << static_cast<std::string>("stay inside");
        ::updraft::test::Rows::newRow("File absolute")
            << static_cast<std::string>(fn("File \"/etc/passwd\"")) << static_cast<std::string>("stay inside");
        ::updraft::test::Rows::newRow("flag needs value")
            << static_cast<std::string>(fn("File /x")) << static_cast<std::string>("needs a value");
        ::updraft::test::Rows::newRow("cmd outside after section")
            << static_cast<std::string>("Section \"a\"\nSectionEnd\nDetailPrint \"x\"\n")
            << static_cast<std::string>("must be inside");
    }

    void semanticErrors()
    {
        UPDRAFT_FETCH(std::string, src);
        UPDRAFT_FETCH(std::string, needle);
        const auto r = compile(src);
        REQUIRE_MESSAGE(!r.ok(), "expected a compile error");
        REQUIRE_MESSAGE(
            ::updraft::base::Text::contains(messages(r), needle),
            (::updraft::test::TextOps::args(std::string("wanted '%1' in:\n%2"), { needle, messages(r) })).c_str());
    }

    void diagnosticsHaveLocation()
    {
        const auto r = compile("Name \"x\"\n\n  Version \"nope\"\n");
        REQUIRE(!r.ok());
        const auto& d = r.diagnostics.front();
        UPDRAFT_COMPARE(d.file, std::string("/root/main.uds"));
        UPDRAFT_COMPARE(d.line, 3);
        UPDRAFT_COMPARE(d.col, 11); // column of the offending token (indent restored)
        REQUIRE(d.toString().starts_with("/root/main.uds:3:11: error:"));
    }

    void platformOpRefused()
    {
        const std::string s = "Function f\nChmod \"x\" 0755\nFunctionEnd\n";
        REQUIRE(compile(s, "linux-x64").ok());
        REQUIRE(compile(s, "macos-arm64").ok());
        const auto w = compile(s, "windows-x64");
        REQUIRE(!w.ok());
        REQUIRE(::updraft::base::Text::contains(messages(w), "not supported on windows"));
        // behind a platform guard the same op is fine everywhere
        const std::string g = "Function f\n${If} ${IsMacOS}\nChmod \"x\" 0755\n${EndIf}\nFunctionEnd\n";
        REQUIRE(compile(g, "windows-x64").ok());
        REQUIRE(compile(g, "windows-x64").program->functions[0].code.empty());
        const std::string sfx = "Function f\nChmod.macos \"x\" 0755\nFunctionEnd\n";
        REQUIRE(compile(sfx, "windows-x64").ok());
        UPDRAFT_COMPARE(compile(sfx, "macos-x64").program->functions[0].code.size(), 1);
    }

    void oldSystemsAreTargets()
    {
        const std::string s =
            "Function f\n${If} ${IsWindows}\nDetailPrint \"win\"\n${ElseIf} ${IsMacOS}\nDetailPrint \"mac\"\n${EndIf}\nFunctionEnd\n";

        const std::map<std::string, std::string> systems
        {
            {
                "windows9x-x86",
                "win"
            },
            {
                "windowsnt-x86",
                "win"
            },
            {
                "macosx-ppc",
                "mac"
            },
            {
                "macosx-x86",
                "mac"
            },
            {
                "macos9-ppc",
                "mac"
            },
            {
                "macos9-m68k",
                "mac"
            }
        };

        for (const auto& [system, word] : systems)
        {
            const auto target = Target::parse(system);
            REQUIRE_MESSAGE(target, system);
            const auto r = compile(s, system);
            REQUIRE_MESSAGE(r.ok(), system << ": " << messages(r));
            const auto& code = r.program->functions[0].code;
            REQUIRE_MESSAGE((code.size() == 1 && code[0].args.size() == 1 && code[0].args[0] == word), system);
        }

        for (const char* none : { "windows9x-arm64", "macos9-x86", "windows95-x86", "macosx-", "macos9" })
        {
            REQUIRE_MESSAGE(!Target::parse(none), none);
        }
    }

    void constantFoldingRemovesDeadBranches()
    {
        const std::string s = R"(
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
        for (const auto& [target, expect] :
             { std::pair{ "windows-x64", "win" }, { "macos-arm64", "mac" }, { "linux-x64", "lin" } })
        {
            const auto r = compile(s, target);
            REQUIRE_MESSAGE(r.ok(), (messages(r)).c_str());
            const auto& c = r.program->functions[0].code;
            UPDRAFT_COMPARE(c.size(), 1);
            UPDRAFT_COMPARE(c[0].args[0], std::string(expect));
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
)",
                               "linux-x64");
        REQUIRE_MESSAGE(k.ok(), (messages(k)).c_str());
        UPDRAFT_COMPARE(opsOf(k.program->functions[0].code), std::vector<std::string>({ "DetailPrint" }));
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
        REQUIRE_MESSAGE(r.ok(), (messages(r)).c_str());
        const auto& c = r.program->functions[0].code;
        UPDRAFT_COMPARE(opsOf(c), std::vector<std::string>(
        {
            "__jf", "DetailPrint", "__jmp", "__jf", "DetailPrint", "__jmp", "DetailPrint", "DetailPrint"
        }));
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
        REQUIRE_MESSAGE(r.ok(), (messages(r)).c_str());
        const auto& c = r.program->functions[0].code;
        UPDRAFT_COMPARE(opsOf(c), std::vector<std::string>(
        {
            "StrCpy", "__jf", "DetailPrint", "IntOp", "__jmp", "__jf", "IntOp", "__jmp", "StrCmp", "__jmp"
        }));
        UPDRAFT_COMPARE(c[1].target, 5); // loop exit
        UPDRAFT_COMPARE(c[4].target, 1); // back to test
        UPDRAFT_COMPARE(c[5].target, 8);
        UPDRAFT_COMPARE(c[7].target, 5);
        UPDRAFT_COMPARE(c[8].args[2], std::string("5")); // StrCmp label resolved to instruction index
        UPDRAFT_COMPARE(c[9].target, 5);
    }

    void nofailAndFlags()
    {
        const auto r = compile(
            "Function f\nDelete \"x\" /nofail\nRMDir /r \"d\"\nExecWait \"cmd\" $0 /timeout 500\nFunctionEnd\n");
        REQUIRE_MESSAGE(r.ok(), (messages(r)).c_str());
        const auto& c = r.program->functions[0].code;
        REQUIRE(c[0].nofail);
        UPDRAFT_COMPARE(c[1].flags.at("r"), std::vector<std::string>({ "1" }));
        UPDRAFT_COMPARE(c[2].flags.at("timeout"), std::vector<std::string>({ "500" }));
        UPDRAFT_COMPARE(c[2].args, std::vector<std::string>({ "cmd", "0" }));
    }

    void absolutePosixPathIsNotAFlag()
    {
        const auto r = compile("Function f\nDelete /tmp/x\nCreateDirectory /opt\nFunctionEnd\n");
        REQUIRE_MESSAGE(r.ok(), (messages(r)).c_str());
        UPDRAFT_COMPARE(r.program->functions[0].code[0].args[0], std::string("/tmp/x"));
        UPDRAFT_COMPARE(r.program->functions[0].code[1].args[0], std::string("/opt"));
    }

    void wizardBranding()
    {
        ::updraft::test::TempDir d;
        ::updraft::test::Dir(d.path()).mkpath("art");

        for (const char* f : { "art/logo.png", "art/side.jpg" })
        {
            ::updraft::test::File file(::updraft::test::Dir(d.path()).filePath(std::string_view(f)));
            REQUIRE(file.open(::updraft::test::File::WriteOnly));
            file.write("img");
        }

        const std::string src =
            "WizardIcon \"art/logo.png\"\nWizardImage \"art/./side.jpg\"\nWizardColor \"#0f766e\"\n";
        const auto r = compile(src, "linux-x64", d.path());
        REQUIRE_MESSAGE(r.ok(), (messages(r)).c_str());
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

        const auto bad = [&](const std::string& line, const std::string& needle)
        {
            const auto e = compile(line + "\n", "linux-x64", d.path());
            return !e.ok() && ::updraft::base::Text::contains(messages(e), needle) ? std::string() : messages(e);
        };

        UPDRAFT_COMPARE(bad("WizardColor \"teal\"", "must be a colour"), std::string());
        UPDRAFT_COMPARE(bad("WizardColor \"#12345\"", "must be a colour"), std::string());
        UPDRAFT_COMPARE(bad("WizardIcon \"/etc/logo.png\"", "stay inside"), std::string());
        UPDRAFT_COMPARE(bad("WizardIcon \"../logo.png\"", "stay inside"), std::string());
        UPDRAFT_COMPARE(bad("WizardImage \"$INSTDIR/x.png\"", "literal path"), std::string());
        UPDRAFT_COMPARE(bad("WizardImage \"art/side.gif\"", "must be a .png"), std::string());
        UPDRAFT_COMPARE(bad("WizardIcon \"art/missing.png\"", "not a file in the payload"), std::string());
        UPDRAFT_COMPARE(bad("WizardIcon", "expects 1 argument"), std::string());
        UPDRAFT_COMPARE(bad("Section \"a\"\nWizardColor \"#000000\"\nSectionEnd", "only allowed outside"),
                        std::string());
    }

    void fileResolution()
    {
        ::updraft::test::TempDir d;
        ::updraft::test::Dir root(d.path());
        root.mkpath("bin/lib");
        root.mkpath("empty/sub");
        auto write = [&](const std::string& p, const std::string& c, ::updraft::test::File::Permissions perm = {})
        {
            ::updraft::test::File f(root.filePath(p));
            REQUIRE(f.open(::updraft::test::File::WriteOnly));
            f.write(c);
            f.close();

            if (perm)
            {
                f.setPermissions(perm);
            }
        };

        write("bin/app", "A",
              ::updraft::test::File::ReadOwner | ::updraft::test::File::WriteOwner | ::updraft::test::File::ExeOwner);
        write("bin/lib/x.dat", "X");
        write("bin/skip.tmp", "T");
        write("a.txt", "a");
        write("b.txt", "b");
        const std::string body = "Function f\n%1\nFunctionEnd\n";
        auto entries = [&](const std::string& line)
        {
            const auto r = compile(::updraft::base::Text::qtArg(body, line), "linux-x64", d.path());

            if (!r.ok())
            {
                return ::updraft::test::JsonOps::array(
                    { ::updraft::test::JsonOps::object({ { "error", messages(r) } }) });
            }

            return r.program->functions[0].code[0].data;
        };

        auto dests = [](const ::updraft::base::Json& a)
        {
            std::vector<std::string> l;

            for (const auto& v : a)
            {
                ::updraft::test::ListOps::append(
                    l, { (v.contains("dir") ? "dir:" + v["dir"].asString() : v["dest"].asString()) });
            }

            return l;
        };

        UPDRAFT_COMPARE(dests(entries("File \"*.txt\"")), std::vector<std::string>({ "a.txt", "b.txt" }));
        UPDRAFT_COMPARE(dests(entries("File \"bin/app\"")),
                        std::vector<std::string>({ "app" })); // dir part is not kept without /r
        UPDRAFT_COMPARE(dests(entries("File /r /x \"*.tmp\" \"bin\"")),
                        std::vector<std::string>({ "dir:bin", "bin/app", "dir:bin/lib", "bin/lib/x.dat" }));
        UPDRAFT_COMPARE(dests(entries("File /r \"bin\\*\"")),
                        std::vector<std::string>({ "app", "dir:lib", "lib/x.dat", "skip.tmp" }));
        UPDRAFT_COMPARE(dests(entries("File /oname=sub/renamed.txt \"a.txt\"")),
                        std::vector<std::string>({ "sub/renamed.txt" }));
        UPDRAFT_COMPARE(dests(entries("File /r \"empty\"")),
                        std::vector<std::string>({ "dir:empty", "dir:empty/sub" }));

        const auto app = entries("File \"bin/app\"")[0];
        UPDRAFT_COMPARE(int(app["size"].asInt()), 1);
        UPDRAFT_COMPARE(app["sha256"].asString(),
                        std::string("559aead08264d5795d3909718cdd05abd49572e84fe55590eef31a88a08fdffd"));
        UPDRAFT_COMPARE(app["src"].asString(), std::string("bin/app"));
#ifndef _WIN32
        UPDRAFT_COMPARE(int(app["mode"].asInt()), 0755);
        UPDRAFT_COMPARE(int(entries("File \"a.txt\"")[0]["mode"].asInt()), 0644);
#endif
        REQUIRE(entries("File \"nothing*\"")[0].contains("error"));
        REQUIRE(
            ::updraft::base::Text::contains(entries("File /oname=x \"*.txt\"")[0]["error"].asString(), "exactly one"));
        REQUIRE(entries("File \"bin\"")[0].contains("error")); // directory without /r matches nothing
        // duplicate destination from two patterns
        REQUIRE(::updraft::base::Text::contains(entries("File \"a.txt\" \"a.txt\"")[0]["error"].asString(),
                                                "same destination"));
        // without a payload dir nothing is resolved (lint)
        REQUIRE(compile(::updraft::base::Text::qtArg(body, "File \"anything\""), "linux-x64").ok());
        // dead code is never resolved
        REQUIRE(compile(::updraft::base::Text::qtArg(body, "${If} ${IsWindows}\nFile \"missing\"\n${EndIf}"),
                        "linux-x64", d.path())
                    .ok());
#ifndef _WIN32
        REQUIRE(::updraft::test::File::link(root.filePath("a.txt"), root.filePath("lnk.txt")));
        REQUIRE(::updraft::base::Text::contains(entries("File \"lnk.txt\"")[0]["error"].asString(), "symlink"));
#endif
    }

    void lintCoversAllPlatforms()
    {
        const std::string src =
            "Function f\n${If} ${IsMacOS}\nChmod \"x\" 1\n${EndIf}\n${If} ${IsWindows}\nFrobnicate\n${EndIf}\nFunctionEnd\n";
        CompileOptions o;
        const auto d = lintSource("m.uds", src, o);
        REQUIRE(hasErrors(d));
        REQUIRE_MESSAGE(d.size() == 1, (std::to_string(d.size()) + ": " +
                                        (d.empty() ? std::string() : d[0].toString() + " | " + d.back().toString()))
                                           .c_str()); // dead-branch Chmod is fine; unknown command reported once
        REQUIRE(d[0].message.find("unknown command") != std::string::npos);
    }

    // Activation URLs are read as RFC 3986 ASCII URLs (base::Url) and kept as written, scheme and host lower-cased: an
    // escape is not decoded (QUrl turned %2F into '/', a different path), a host stays in its ASCII (punycode) form,
    // and a URL with spaces, broken escapes or non-ASCII is refused rather than repaired.
    void activationUrlsAreReadStrictly()
    {
        const auto activation = [](const std::string& url, const std::string& deactivate = {})
        {
            const std::string d = deactivate.empty() ? std::string() : " /deactivate " + deactivate;
            return compile("Product \"p\"\nVersion \"1.0.0\"\nVar K\nActivation \"" + url + "\" /page p /key K" + d +
                           "\nPage custom \"p\"\nField text K \"k\"\nPageEnd\n");
        };

        const auto urls = [&](const std::string& url, const std::string& deactivate = {})
        {
            const auto r = activation(url, deactivate);
            return r.ok() ? r.program->activation.url + " " + r.program->activation.deactivateUrl
                          : "error: " + messages(r);
        };

        UPDRAFT_COMPARE(
            urls("HTTPS://H.Example.COM:8443/v1/activate?x=1#f", "auto"),
            std::string("https://h.example.com:8443/v1/activate?x=1#f https://h.example.com:8443/v1/deactivate?x=1#f"));
        UPDRAFT_COMPARE(urls("https://h/v1/%41ctivate"), std::string("https://h/v1/%41ctivate "));
        UPDRAFT_COMPARE(urls("https://h/v1/a%2Fb/activate", "auto"),
                        std::string("https://h/v1/a%2Fb/activate https://h/v1/a%2Fb/deactivate"));
        UPDRAFT_COMPARE(urls("https://xn--bcher-kva.de/v1/activate"),
                        std::string("https://xn--bcher-kva.de/v1/activate "));
        UPDRAFT_COMPARE(urls("http://127.0.0.1:9/v1/activate", "http://localhost/x"),
                        std::string("http://127.0.0.1:9/v1/activate http://localhost/x"));

        for (const std::string& bad :
             {
                 std::string("https://b\xC3\xBC"
                             "cher.de/v1/activate"),
                 std::string("https://h/v1/a b/activate"), std::string("https://h/v1/activate?q=%zz"),
                 std::string("http://h/v1/activate"), std::string("ftp://h/x"), std::string("//h/v1/activate"),
                 std::string("https:///v1/activate")
             })
        {
            REQUIRE_MESSAGE(::updraft::base::Text::contains(urls(bad), "the activation URL must be https://"),
                            (bad + ": " + urls(bad)).c_str());
        }

        REQUIRE(::updraft::base::Text::contains(urls("https://h/v1/a b/activate", "auto"),
                                                "/deactivate auto needs an activation URL ending in /activate"));
        REQUIRE(::updraft::base::Text::contains(urls("https://h/v1/activate", "\"https://h/a b\""),
                                                "/deactivate must be an https URL"));
        REQUIRE(::updraft::base::Text::contains(urls("https://h/v1/go", "auto"),
                                                "/deactivate auto needs an activation URL ending in /activate"));
    }

    void irRoundTripsThroughJson()
    {
        const auto r = compile(
            "Product \"p\"\nVersion \"1.0.0\"\nFunction f\n${If} $0 == 1\nDetailPrint \"x\"\n${EndIf}\nFunctionEnd\n"
            "Section \"s\" ID /o\nCall f\nSectionEnd\n");
        REQUIRE_MESSAGE(r.ok(), (messages(r)).c_str());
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
        updraft::base::Json code = j["functions"][0]["code"];
        updraft::base::Json f0 = j["functions"][0];
        updraft::base::Json fns = j["functions"];
        updraft::base::Json bad2 = j;
        updraft::base::Json::Array c = code.array();
        updraft::base::Json::Array fa = fns.array();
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
        REQUIRE_MESSAGE(plain.ok(), (messages(plain)).c_str());
        UPDRAFT_COMPARE(plain.program->toJson()["format"].asInt(), std::int64_t(1));
        const auto req = compile(
            "Product \"p\"\nVersion \"1.0.0\"\nRequires diskspace 10MB\nSection \"s\"\nDetailPrint \"x\"\nSectionEnd\n");
        REQUIRE_MESSAGE(req.ok(), (messages(req)).c_str());
        const updraft::base::Json j = req.program->toJson();
        UPDRAFT_COMPARE(j["format"].asInt(), std::int64_t(2));
        std::string err;
        REQUIRE_MESSAGE(Program::fromJson(j, &err), err.c_str());
        updraft::base::Json future = j;
        const auto memory = compile(
            "Product \"p\"\nVersion \"1.0.0\"\nRequires memory 4GB\nSection \"s\"\nDetailPrint \"x\"\nSectionEnd\n");
        REQUIRE_MESSAGE(memory.ok(), (messages(memory)).c_str());
        UPDRAFT_COMPARE(memory.program->toJson()["format"].asInt(),
                        std::int64_t(4)); // an older setup would not know what to check
        future.set("format", Program::kFormat + 1);
        REQUIRE(!Program::fromJson(future, &err));
        REQUIRE(err.find("unsupported script format") != std::string::npos);
    }
};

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
UPDRAFT_CASE(TstUdsCompile, reservedDefineRefused)
UPDRAFT_DATA_CASE(TstUdsCompile, preprocessorErrors)
UPDRAFT_CASE(TstUdsCompile, header)
UPDRAFT_DATA_CASE(TstUdsCompile, semanticErrors)
UPDRAFT_CASE(TstUdsCompile, diagnosticsHaveLocation)
UPDRAFT_CASE(TstUdsCompile, platformOpRefused)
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
UPDRAFT_CASE(TstUdsCompile, oldSystemsAreTargets)
