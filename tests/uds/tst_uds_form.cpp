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
    const auto lintSource = uds::lintSource("t.uds", s, {});

    for (const auto& x : lintSource)
    {
        if (why)
        {
            *why += x.toString() + "\n";
        }
    }

    return !uds::hasErrors(lintSource);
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

    auto first = change.edits.begin();
    for (std::size_t i = 0; i < before.size(); ++i)
    {
        if (first != change.edits.end() && first->line == int(i) + 1)
        {
            at += first->lines.size();
            ++first;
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
    const FormSource source(script());

    REQUIRE(source.pages().size() == 1);

    const auto& page = source.pages()[0];

    CHECK(page.title == "Options");
    CHECK(page.id == "opts");
    CHECK(page.editable);
    REQUIRE(page.fields.size() == 4);
    CHECK(page.fields[0].ir.pattern == "[a-z]+");
    CHECK(page.fields[0].ir.required);
    CHECK(page.fields[2].ir.showIf == "MORE");
    CHECK(page.fields[3].ir.label == "The \"kind\"");
    CHECK(page.fields[3].ir.options == std::vector<std::string>{ "a", "b" });
    CHECK(compiles(script()));
}

TEST_CASE("form: a change keeps the comment, the indent and every other line")
{
    const FormSource source(script());
    FieldIR to = source.pages()[0].fields[0].ir;
    to.label = "Say \"who\"; # please";
    const auto result = source.change(0, 0, to);

    CHECK(result.edits.size() == 1);

    const std::string out = changed(script(), result);

    CHECK(base::Text::contains(
        out, "  Field text WHO 'Say \"who\"; # please' \"anon\" /pattern \"[a-z]+\" /required   ; keep me\n"));

    const FormSource again(out);

    CHECK(again.pages()[0].fields[0].ir.label == to.label);
    CHECK(compiles(out));
}

TEST_CASE("form: a new name is used everywhere it was, and nowhere else")
{
    const FormSource source(kScript);
    FieldIR to = source.pages()[0].fields[0].ir;
    to.var = "person";
    const std::string out = changed(kScript, source.change(0, 0, to));

    CHECK(base::Text::contains(out, "Var PERSON      ; who it is for"));
    CHECK(base::Text::contains(out, "\"$PERSON $(PERSON) $$WHO $WHOLE\"   ; $WHO in words"));

    FieldIR check = source.pages()[0].fields[1].ir;
    check.var = "DEEP";
    const std::string deep = changed(script(), FormSource(script()).change(0, 1, check));

    CHECK(base::Text::contains(deep, "Var DEEP DETAIL"));
    CHECK(base::Text::contains(deep, "/if DEEP"));
    CHECK(compiles(deep));
}

TEST_CASE("form: names and texts that can't be are refused with the reason")
{
    const FormSource source(script());
    const FieldIR good = source.pages()[0].fields[0].ir;

    for (const char* name : { "", "1A", "a b", "INSTDIR", "KIND", "R1", "ä" })
    {
        FieldIR bad = good;
        bad.var = name;

        INFO(name);
        CHECK(!source.change(0, 0, bad).ok());
    }

    for (const char* label : { "ends in $\\", "two\nlines" })
    {
        FieldIR bad = good;
        bad.label = label;

        INFO(label);
        CHECK(!source.change(0, 0, bad).ok());
    }

    FieldIR one = source.pages()[0].fields[3].ir;
    one.options = { "a" };

    CHECK(!source.change(0, 3, one).ok());
    CHECK(!source.change(0, 9, good).ok());
    CHECK(!source.change(4, 0, good).ok());
}

TEST_CASE("form: every kind of field can be added and the script still compiles")
{
    std::string text = script();

    for (const char* kind : { "text", "check", "dir", "combo", "radio", "text" })
    {
        const FormSource source(text);

        text = changed(text, source.addField(0, kind));

        std::string why;
        const bool ok = compiles(text, &why);

        INFO(kind, "\n", why, text);
        CHECK(ok);
        CHECK(FormSource(text).pages()[0].fields.back().ir.kind == kind);
    }

    CHECK(FormSource(text).pages()[0].fields.size() == 10);
    CHECK(base::Text::contains(text, "Var TEXT2"));
}

TEST_CASE("form: moving swaps two fields, never above the checkbox one depends on")
{
    const FormSource source(script());
    const std::string out = changed(script(), source.move(0, 0, 1));

    CHECK(FormSource(out).pages()[0].fields[0].ir.var == "MORE");
    CHECK(compiles(out));
    CHECK(!source.move(0, 2, -1).ok());
    CHECK(!source.move(0, 1, 1).ok());
    CHECK(!source.move(0, 0, -1).ok());
    CHECK(!source.move(0, 3, 1).ok());
}

TEST_CASE("form: removing takes the variable along only when nothing else uses it")
{
    const FormSource source(script());
    const std::string kind = changed(script(), source.removeField(0, 3));

    CHECK(!base::Text::contains(kind, "KIND"));

    const std::string who = changed(script(), source.removeField(0, 0));

    CHECK(base::Text::contains(who, "Var WHO"));
    CHECK(compiles(who));

    const std::string more = changed(script(), source.removeField(0, 1)); // another field depended on it

    CHECK(base::Text::contains(more, "Var DETAIL"));
    CHECK(!base::Text::contains(more, "MORE"));
    CHECK(compiles(more));

    const std::string none = changed(script(), source.removePage(0));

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
    const auto compiled = uds::compileSource("t.uds", first, {});

    REQUIRE(compiled.ok());

    std::vector<std::string> types;

    for (const auto& p : compiled.program->pages)
    {
        types.push_back(p.type);
    }

    CHECK(types == std::vector<std::string>{ "welcome", "directory", "components", "custom", "instfiles", "finish" });
    CHECK(FormSource("").addPage("x").ok());
}

TEST_CASE("form: a title changes, the rest of its line does not")
{
    const std::string text = base::Text::replaceAll(script(), "\"Options\"  ", "\"Options\" /validate Check  ") +
                             "Function Check\nFunctionEnd\n";
    const std::string out = changed(text, FormSource(text).retitle(0, "Choices"));

    CHECK(base::Text::contains(out, "Page custom \"opts\" \"Choices\" /validate Check   ; asked first"));
    CHECK(compiles(out));
    CHECK(!FormSource(text).retitle(0, "").ok());
}

TEST_CASE("form: what it can't change safely is left to the script")
{
    const std::string text =
        "Var A\nVar B\nVar C\nPage custom \"p\"\n  Field text A \\\n    \"Label\"\n!ifdef X\n  Field text B \"B\"\n!endif\n  Field text C \"C\" /new\nPageEnd\n"
        "!macro M n\nPage custom \"${n}\"\n  Field text A \"A\"\nPageEnd\n!macroend\nPage custom \"open\"\n  Field text A \"A\"\n";
    const FormSource source(text);

    REQUIRE(source.pages().size() == 3);

    const auto& page = source.pages()[0];

    REQUIRE(page.fields.size() == 3);
    CHECK(!page.fields[0].editable);
    CHECK(page.fields[1].editable);
    CHECK(!page.fields[2].editable);
    CHECK(!source.move(0, 1, -1).ok());
    CHECK(!source.pages()[1].editable);
    CHECK(!source.pages()[2].editable);
    CHECK(!source.addField(1, "text").ok());
    CHECK(!source.removePage(2).ok());
}

TEST_CASE("form: the examples read, and writing a field again changes its line only")
{
    for (const char* name : { "integrated-app/integrated.uds", "hello-app/hello.uds" })
    {
        const std::string content =
            base::Fs::readFile(std::string(UPDRAFT_EXAMPLES_DIR) + "/" + name, 1 << 20).value_or("");

        REQUIRE(!content.empty());

        const FormSource source(content);
        for (std::size_t p = 0; p < source.pages().size(); ++p)
        {
            for (std::size_t i = 0; i < source.pages()[p].fields.size(); ++i)
            {
                const std::string out = changed(content, source.change(int(p), int(i), source.pages()[p].fields[i].ir));

                CHECK(compiles(out));
                CHECK(FormSource(out).pages()[p].fields[i].ir.label == source.pages()[p].fields[i].ir.label);
            }
        }
    }
}

TEST_CASE("form: requirements are read, added, changed and removed by line")
{
    using R = FormSource::Requirement;
    const std::string text =
        "Product a\n!define APP \"Acme\"\n!define LONG \"${APP} Pro\"\nName \"${LONG}\"\nVersion 1.2.0\nInstallDir \"$TEMP/a\"\n"
        "Section \"s\"\nSectionEnd\n";

    CHECK(FormSource(text).programName() == "Acme Pro");
    CHECK(FormSource(text).shown("Open $NAME $VERSION in $INSTDIR") == "Open Acme Pro 1.2.0 in $INSTDIR");

    std::string out =
        changed(text, FormSource(text).addRequirement(R
        {
            .kind = "os",
            .values = { "macos>=12", "linux" }
        }));

    CHECK(base::Text::contains(out, "InstallDir \"$TEMP/a\"\nRequires os \"macos>=12\" linux\nSection"));
    out = changed(out, FormSource(out).addRequirement(R
    {
        .kind = "memory",
        .values = { "4GB" }
    }));
    CHECK(base::Text::contains(out, "linux\nRequires memory 4GB\nSection"));
    CHECK(compiles(out));

    const std::string disk =
        base::Text::replaceAll(out, "Requires memory 4GB", "  Requires diskspace 1GB /dir \"$TEMP\"   ; room");
    const FormSource source(disk);

    REQUIRE(source.requirements().size() == 2);

    R requirement = source.requirements()[1];
    requirement.values = { "2 GB" };
    const std::string more = changed(disk, source.changeRequirement(1, requirement));

    CHECK(base::Text::contains(more, "\n  Requires diskspace \"2 GB\" /dir \"$TEMP\"   ; room\n"));
    CHECK(compiles(more));
    requirement.values = { "plenty" };
    CHECK(base::Text::contains(source.changeRequirement(1, requirement).error, "takes one size"));
    CHECK(!source.addRequirement(R
    {
        .kind = "os",
        .values = { "amiga" }
    }).ok());
    CHECK(changed(out, FormSource(out).removeRequirement(1)) ==
          base::Text::replaceAll(out, "Requires memory 4GB\n", ""));
}

TEST_CASE("form: a requirement it can't change safely is left to the script")
{
    const FormSource source(
        "Requires os \\\n  macos\nRequires memory ${NEED}\n!ifdef X\nRequires diskspace 1GB\n!endif\nRequires gpu 1\n");

    REQUIRE(source.requirements().size() == 4);
    CHECK(!source.requirements()[0].editable);
    CHECK(!source.requirements()[1].editable);
    CHECK((source.requirements()[2].editable && !source.requirements()[2].always));
    CHECK(!source.requirements()[3].editable);
    CHECK(!source.removeRequirement(0).ok());
    CHECK(!source.removeRequirement(9).ok());
}
