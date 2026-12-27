// The custom pages of a script as the form designer sees and changes them: only the lines that have to change do.
#include "updraft/uds/Compiler.h"
#include "updraft/uds/FormSource.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include "support/Test.h"

#include <algorithm>

using namespace updraft;
using uds::FieldIR;
using uds::FormSource;

namespace
{

const std::string kScript = R"(; An example, "quoted"
Product "acme"
Name "Acme"
Version 1.0.0
InstallDir "$APPDIR/Acme"
Var WHO      ; who it is for
Var MORE DETAIL
Var KIND

Page welcome
Page custom "opts" "Options"   ; asked first
  ; the person
  Field text   WHO    "Your name" "anon" /required /pattern "[a-z]+"   ; keep me
  Field check  MORE   "More" "0"
  Field dir    DETAIL "Folder" "$INSTDIR/x" /if MORE
  Field combo  KIND   'The "kind"' "b" /options "a|b"
PageEnd
Page instfiles

Section "Main"
  FileWrite "$INSTDIR/who.txt" "$WHO $(WHO) $$WHO $WHOLE"   ; $WHO in words
SectionEnd
)";

std::vector<std::string> linesOf(const std::string& s)
{
    return base::Text::split(s, '\n');
}

bool compiles(const std::string& s, std::string* why = nullptr)
{
    const auto d = uds::lintSource("t.uds", s, {});

    for (const auto& x : d)
    {
        if (why)
        {
            *why += x.toString() + "\n";
        }
    }

    return !uds::hasErrors(d);
}

// `change` on `script`; every line it does not name has to be where it was.
std::string changed(const std::string& script, const FormSource::Change& change)
{
    INFO(change.error);
    REQUIRE(change.ok());
    const std::string out = FormSource::apply(script, change.edits);
    const auto before = linesOf(script);
    const auto after = linesOf(out);
    std::size_t at = 0;

    auto e = change.edits.begin();
    for (std::size_t i = 0; i < before.size(); ++i)
    {
        if (e != change.edits.end() && e->line == int(i) + 1)
        {
            at += e->lines.size();
            ++e;
            continue;
        }

        REQUIRE(at < after.size());
        UPDRAFT_COMPARE(after[at++], before[i]);
    }

    UPDRAFT_COMPARE(at, after.size());
    return out;
}

std::string script()
{
    return base::Text::replaceAll(kScript, " $WHOLE", "");
}

} // namespace

TEST_CASE("form: reads pages and fields")
{
    const FormSource f(script());
    REQUIRE(f.pages().size() == 1);
    const auto& p = f.pages()[0];
    CHECK(p.title == "Options");
    CHECK(p.id == "opts");
    CHECK(p.editable);
    REQUIRE(p.fields.size() == 4);
    CHECK(p.fields[0].ir.pattern == "[a-z]+");
    CHECK(p.fields[0].ir.required);
    CHECK(p.fields[2].ir.showIf == "MORE");
    CHECK(p.fields[3].ir.label == "The \"kind\"");
    CHECK(p.fields[3].ir.options == std::vector<std::string>{ "a", "b" });
    CHECK(compiles(script()));
}

TEST_CASE("form: a change keeps the comment, the indent and every other line")
{
    const FormSource f(script());
    FieldIR to = f.pages()[0].fields[0].ir;
    to.label = "Say \"who\"; # please";
    const auto c = f.change(0, 0, to);
    CHECK(c.edits.size() == 1);
    const std::string out = changed(script(), c);
    CHECK(base::Text::contains(
        out, "  Field text WHO 'Say \"who\"; # please' \"anon\" /pattern \"[a-z]+\" /required   ; keep me\n"));
    const FormSource again(out);
    CHECK(again.pages()[0].fields[0].ir.label == to.label);
    CHECK(compiles(out));
}

TEST_CASE("form: a new name is used everywhere it was, and nowhere else")
{
    const FormSource f(kScript);
    FieldIR to = f.pages()[0].fields[0].ir;
    to.var = "person";
    const std::string out = changed(kScript, f.change(0, 0, to));
    CHECK(base::Text::contains(out, "Var PERSON      ; who it is for"));
    CHECK(base::Text::contains(out, "\"$PERSON $(PERSON) $$WHO $WHOLE\"   ; $WHO in words"));
    FieldIR check = f.pages()[0].fields[1].ir;
    check.var = "DEEP";
    const std::string deep = changed(script(), FormSource(script()).change(0, 1, check));
    CHECK(base::Text::contains(deep, "Var DEEP DETAIL"));
    CHECK(base::Text::contains(deep, "/if DEEP"));
    CHECK(compiles(deep));
}

TEST_CASE("form: names and texts that can't be are refused with the reason")
{
    const FormSource f(script());
    const FieldIR good = f.pages()[0].fields[0].ir;

    for (const char* name : { "", "1A", "a b", "INSTDIR", "KIND", "R1", "ä" })
    {
        FieldIR bad = good;
        bad.var = name;
        INFO(name);
        CHECK(!f.change(0, 0, bad).ok());
    }

    for (const char* label : { "ends in $\\", "two\nlines" })
    {
        FieldIR bad = good;
        bad.label = label;
        INFO(label);
        CHECK(!f.change(0, 0, bad).ok());
    }

    FieldIR one = f.pages()[0].fields[3].ir;
    one.options = { "a" };
    CHECK(!f.change(0, 3, one).ok());
    CHECK(!f.change(0, 9, good).ok());
    CHECK(!f.change(4, 0, good).ok());
}

TEST_CASE("form: every kind of field can be added and the script still compiles")
{
    std::string s = script();

    for (const char* kind : { "text", "check", "dir", "combo", "radio", "text" })
    {
        const FormSource f(s);
        s = changed(s, f.addField(0, kind));
        std::string why;
        const bool ok = compiles(s, &why);
        INFO(kind, "\n", why, s);
        CHECK(ok);
        CHECK(FormSource(s).pages()[0].fields.back().ir.kind == kind);
    }

    CHECK(FormSource(s).pages()[0].fields.size() == 10);
    CHECK(base::Text::contains(s, "Var TEXT2"));
}

TEST_CASE("form: moving swaps two fields, never above the checkbox one depends on")
{
    const FormSource f(script());
    const std::string out = changed(script(), f.move(0, 0, 1));
    CHECK(FormSource(out).pages()[0].fields[0].ir.var == "MORE");
    CHECK(compiles(out));
    CHECK(!f.move(0, 2, -1).ok());
    CHECK(!f.move(0, 1, 1).ok());
    CHECK(!f.move(0, 0, -1).ok());
    CHECK(!f.move(0, 3, 1).ok());
}

TEST_CASE("form: removing takes the variable along only when nothing else uses it")
{
    const FormSource f(script());
    const std::string kind = changed(script(), f.removeField(0, 3));
    CHECK(!base::Text::contains(kind, "KIND"));
    const std::string who = changed(script(), f.removeField(0, 0));
    CHECK(base::Text::contains(who, "Var WHO"));
    CHECK(compiles(who));
    const std::string more = changed(script(), f.removeField(0, 1)); // another field depended on it
    CHECK(base::Text::contains(more, "Var DETAIL"));
    CHECK(!base::Text::contains(more, "MORE"));
    CHECK(compiles(more));
    const std::string none = changed(script(), f.removePage(0));
    CHECK(FormSource(none).pages().empty());
    CHECK(base::Text::contains(none, "Var WHO"));
    CHECK(!base::Text::contains(none, "DETAIL"));
    CHECK(compiles(none));
}

TEST_CASE("form: a page is added before the installation, with the usual pages around it when there were none")
{
    const std::string out = changed(script(), FormSource(script()).addPage("More options"));
    CHECK(base::Text::contains(out, "PageEnd\nPage custom \"options\" \"More options\"\n"));
    CHECK(compiles(out));
    const std::string bare =
        "Product \"a\"\nName \"A\"\nVersion 1.0.0\nInstallDir \"$APPDIR/A\"\n\nSection \"Main\"\nSectionEnd\n";
    const std::string first = changed(bare, FormSource(bare).addPage("Options"));
    const auto r = uds::compileSource("t.uds", first, {});
    REQUIRE(r.ok());
    std::vector<std::string> types;

    for (const auto& p : r.program->pages)
    {
        types.push_back(p.type);
    }

    CHECK(types == std::vector<std::string>{ "welcome", "directory", "components", "custom", "instfiles", "finish" });
    CHECK(FormSource("").addPage("x").ok());
}

TEST_CASE("form: a title changes, the rest of its line does not")
{
    const std::string s = base::Text::replaceAll(script(), "\"Options\"  ", "\"Options\" /validate Check  ") +
                          "Function Check\nFunctionEnd\n";
    const std::string out = changed(s, FormSource(s).retitle(0, "Choices"));
    CHECK(base::Text::contains(out, "Page custom \"opts\" \"Choices\" /validate Check   ; asked first"));
    CHECK(compiles(out));
    CHECK(!FormSource(s).retitle(0, "").ok());
}

TEST_CASE("form: what it can't change safely is left to the script")
{
    const std::string s =
        "Var A\nVar B\nVar C\nPage custom \"p\"\n  Field text A \\\n    \"Label\"\n!ifdef X\n  Field text B \"B\"\n!endif\n  Field text C \"C\" /new\nPageEnd\n"
        "!macro M n\nPage custom \"${n}\"\n  Field text A \"A\"\nPageEnd\n!macroend\nPage custom \"open\"\n  Field text A \"A\"\n";
    const FormSource f(s);
    REQUIRE(f.pages().size() == 3);
    const auto& p = f.pages()[0];
    REQUIRE(p.fields.size() == 3);
    CHECK(!p.fields[0].editable);
    CHECK(p.fields[1].editable);
    CHECK(!p.fields[2].editable);
    CHECK(!f.move(0, 1, -1).ok());
    CHECK(!f.pages()[1].editable);
    CHECK(!f.pages()[2].editable);
    CHECK(!f.addField(1, "text").ok());
    CHECK(!f.removePage(2).ok());
}

TEST_CASE("form: the examples read, and writing a field again changes its line only")
{
    for (const char* name : { "integrated-app/integrated.uds", "hello-app/hello.uds" })
    {
        const std::string s = base::Fs::readFile(std::string(UPDRAFT_EXAMPLES_DIR) + "/" + name, 1 << 20).value_or("");
        REQUIRE(!s.empty());

        const FormSource f(s);
        for (std::size_t p = 0; p < f.pages().size(); ++p)
        {
            for (std::size_t i = 0; i < f.pages()[p].fields.size(); ++i)
            {
                const std::string out = changed(s, f.change(int(p), int(i), f.pages()[p].fields[i].ir));
                CHECK(compiles(out));
                CHECK(FormSource(out).pages()[p].fields[i].ir.label == f.pages()[p].fields[i].ir.label);
            }
        }
    }
}

TEST_CASE("form: requirements are read, added, changed and removed by line")
{
    using R = FormSource::Requirement;
    const std::string s =
        "Product a\n!define APP \"Acme\"\n!define LONG \"${APP} Pro\"\nName \"${LONG}\"\nVersion 1.2.0\nInstallDir \"$TEMP/a\"\n"
        "Section \"s\"\nSectionEnd\n";
    CHECK(FormSource(s).programName() == "Acme Pro");
    CHECK(FormSource(s).shown("Open $NAME $VERSION in $INSTDIR") == "Open Acme Pro 1.2.0 in $INSTDIR");

    std::string out = changed(s, FormSource(s).addRequirement(R{ .kind = "os", .values = { "macos>=12", "linux" } }));
    CHECK(base::Text::contains(out, "InstallDir \"$TEMP/a\"\nRequires os \"macos>=12\" linux\nSection"));
    out = changed(out, FormSource(out).addRequirement(R{ .kind = "memory", .values = { "4GB" } }));
    CHECK(base::Text::contains(out, "linux\nRequires memory 4GB\nSection"));
    CHECK(compiles(out));

    const std::string disk =
        base::Text::replaceAll(out, "Requires memory 4GB", "  Requires diskspace 1GB /dir \"$TEMP\"   ; room");
    const FormSource f(disk);
    REQUIRE(f.requirements().size() == 2);
    R r = f.requirements()[1];
    r.values = { "2 GB" };
    const std::string more = changed(disk, f.changeRequirement(1, r));
    CHECK(base::Text::contains(more, "\n  Requires diskspace \"2 GB\" /dir \"$TEMP\"   ; room\n"));
    CHECK(compiles(more));
    r.values = { "plenty" };
    CHECK(base::Text::contains(f.changeRequirement(1, r).error, "takes one size"));
    CHECK(!f.addRequirement(R{ .kind = "os", .values = { "amiga" } }).ok());
    CHECK(changed(out, FormSource(out).removeRequirement(1)) ==
          base::Text::replaceAll(out, "Requires memory 4GB\n", ""));
}

TEST_CASE("form: a requirement it can't change safely is left to the script")
{
    const FormSource f(
        "Requires os \\\n  macos\nRequires memory ${NEED}\n!ifdef X\nRequires diskspace 1GB\n!endif\nRequires gpu 1\n");
    REQUIRE(f.requirements().size() == 4);
    CHECK(!f.requirements()[0].editable);
    CHECK(!f.requirements()[1].editable);
    CHECK((f.requirements()[2].editable && !f.requirements()[2].always));
    CHECK(!f.requirements()[3].editable);
    CHECK(!f.removeRequirement(0).ok());
    CHECK(!f.removeRequirement(9).ok());
}
