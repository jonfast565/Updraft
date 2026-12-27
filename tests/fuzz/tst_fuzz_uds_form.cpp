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
        FormSource f(FormSource::apply(script, c.edits));
    }
}

} // namespace

TEST_CASE("fuzz: form")
{
    test::Random rng(0x61);
    for (int i = 0; i < kTextIters; ++i)
    {
        const std::string s = mutate(rng, kForm);
        const FormSource f(s);
        check(s, f.addPage("New"));
        f.programName();
        check(s, f.addRequirement({ .kind = "memory", .values = { "1GB" } }));

        for (int r = 0; r < int(f.requirements().size()); ++r)
        {
            check(s, f.changeRequirement(r, f.requirements()[std::size_t(r)]));
            check(s, f.removeRequirement(r));
        }

        for (int p = 0; p < int(f.pages().size()); ++p)
        {
            check(s, f.retitle(p, "Other"));
            check(s, f.removePage(p));
            check(s, f.addField(p, "radio"));

            for (int n = 0; n < int(f.pages()[std::size_t(p)].fields.size()); ++n)
            {
                uds::FieldIR to = f.pages()[std::size_t(p)].fields[std::size_t(n)].ir;
                to.var = "RENAMED";
                check(s, f.change(p, n, to));
                check(s, f.move(p, n, 1));
                check(s, f.removeField(p, n));
            }
        }
    }
}

TEST_CASE("fuzz: completion")
{
    test::Random rng(0x62);
    for (int i = 0; i < kTextIters; ++i)
    {
        const std::u16string s = base::Text::toUtf16(mutate(rng, kForm));
        const std::size_t at = rng.bounded(std::uint32_t(s.size() + 1));
        const auto c = uds::Completion::at(s, at);
        REQUIRE(c.length >= 0);
        REQUIRE(std::size_t(c.length) <= at);
    }
}
