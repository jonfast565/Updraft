// Deterministic mutation fuzzing of the designer's reader and of completion: whatever a script holds, neither crashes,
// and a change only names lines that are there, each once.
#include "support/Compare.h"
#include "support/Current.h"
#include "support/Main.h"
#include "support/Rows.h"
#include "support/Skip.h"
#include "support/Suite.h"
#include "support/Teardowns.h"
#include "support/Test.h"
#include "support/Wait.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Completion.h"
#include "updraft/uds/FormSource.h"

using namespace updraft;
using uds::FormSource;

#include "FuzzSupport.h"

namespace
{

const std::string kForm =
    "!define D \"${E}\"\nName \"${D}\"\nRequires os \"macos>=12\" linux ; o\nRequires diskspace 1GB /dir \"$TEMP\"\nVar A\nVar B ; b\nPage custom \"p\" \"Page\" /validate F\n  Field check A \"One\" \"1\"\n  Field combo B 'T\"wo' /options \"x|y\" /if A\n"
    "PageEnd\nPage instfiles\n!macro M x\n/* c */\n!macroend\nSection \"S\"\n  DetailPrint \"$A $(B) ${If}\" \\\n  more\nSectionEnd\n";

void check(const std::string& script, const FormSource::Change& c)
{
    const int lines = int(base::Text::split(script, '\n').size());
    int last = 0;
    for (const auto& e : c.edits)
    {
        REQUIRE(e.line > last);
        REQUIRE(e.line <= lines);
        last = e.line;
    }

    if (c.ok())
    {
        FormSource source(FormSource::apply(script, c.edits));
    }
}

} // namespace

TEST_CASE("fuzz: form")
{
    test::Random rng(0x61);
    for (int i = 0; i < kTextIters; ++i)
    {
        const std::string text = mutate(rng, kForm);
        const FormSource source(text);

        check(text, source.addPage("New"));
        source.programName();
        check(text, source.addRequirement(
        {
            .kind = "memory",
            .values = { "1GB" }
        }));

        for (int r = 0; r < int(source.requirements().size()); ++r)
        {
            check(text, source.changeRequirement(r, source.requirements()[std::size_t(r)]));
            check(text, source.removeRequirement(r));
        }

        for (int p = 0; p < int(source.pages().size()); ++p)
        {
            check(text, source.retitle(p, "Other"));
            check(text, source.removePage(p));
            check(text, source.addField(p, "radio"));

            for (int n = 0; n < int(source.pages()[std::size_t(p)].fields.size()); ++n)
            {
                uds::FieldIR to = source.pages()[std::size_t(p)].fields[std::size_t(n)].ir;
                to.var = "RENAMED";

                check(text, source.change(p, n, to));
                check(text, source.move(p, n, 1));
                check(text, source.removeField(p, n));
            }
        }
    }
}

TEST_CASE("fuzz: completion")
{
    test::Random rng(0x62);
    for (int i = 0; i < kTextIters; ++i)
    {
        const std::u16string wide = base::Text::toUtf16(mutate(rng, kForm));
        const std::size_t at = rng.bounded(std::uint32_t(wide.size() + 1));
        const auto one = uds::Completion::at(wide, at);

        REQUIRE(one.length >= 0);
        REQUIRE(std::size_t(one.length) <= at);
    }
}
