// What the editor offers, by where the cursor is.
#include "updraft/base/Text.h"
#include "updraft/uds/Completion.h"
#include "updraft/uds/OpTable.h"
#include "updraft/uds/ScriptWords.h"

#include "support/Compare.h"
#include "support/Current.h"
#include "support/Main.h"
#include "support/Rows.h"
#include "support/Skip.h"
#include "support/Suite.h"
#include "support/Teardowns.h"
#include "support/Test.h"
#include "support/Wait.h"

#include <algorithm>

using updraft::uds::Completion;

namespace
{

// The cursor is at the '|'.
Completion at(const std::string& marked)
{
    std::u16string wide = updraft::base::Text::toUtf16(marked);
    const std::size_t found = wide.find(u'|');

    wide.erase(found, 1);
    return Completion::at(wide, found);
}

bool offers(const std::string& marked, const std::string& word)
{
    const auto one = at(marked);

    return std::ranges::find(one.words, word) != one.words.end();
}

} // namespace

TEST_CASE("completion: commands fit the place")
{
    CHECK(offers("Pro|", "Product"));
    CHECK(offers("|", "Section"));
    CHECK(!offers("|", "FileWrite"));
    CHECK(offers("Section \"A\"\n  file|", "FileWrite"));
    CHECK(offers("Section \"A\"\n  ${|", "If}"));
    CHECK(offers("Section \"A\"\n  |", "SectionEnd"));
    CHECK(!offers("Section \"A\"\n  |", "Product"));
    CHECK(offers("Section \"A\"\nSectionEnd\n|", "Page"));
    CHECK(at("Page custom \"a\"\n  |").words == std::vector<std::string>{ "Field", "PageEnd" });
    CHECK(at("Section \"ä\"\n  FileW|").length == 5);
    CHECK(offers("!inc|", "!include"));
}

TEST_CASE("completion: flags of the command, each once")
{
    CHECK(offers("Section \"A\" /|", "/required"));
    CHECK(offers("Page custom \"a\"\n Field check A \"b\" /re|", "/required"));
    CHECK(!offers("Page custom \"a\"\n Field check A \"b\" /required /|", "/required"));
    CHECK(offers("Section \"A\"\n File /|", "/r"));
    CHECK(offers("Section \"A\"\n MessageBox MB_OK \"x\" /|", "/SD"));
    CHECK(at("Section \"A\"\n File /|").length == 1);
}

TEST_CASE("completion: variables, defines and predicates")
{
    CHECK(offers("Var Edition\nSection \"A\"\n DetailPrint \"$Ed|", "Edition"));
    CHECK(offers("Section \"A\"\n DetailPrint \"$INST|", "INSTDIR"));
    CHECK(offers("Section \"A\"\n DetailPrint \"$(NA|", "NAME)"));
    CHECK(!offers("Section \"A\"\n DetailPrint \"$$NA|", "NAME"));
    CHECK(offers("!define APP \"x\"\nName \"${A|", "APP}"));
    CHECK(offers("!define APP \"x\"\nName \"${A|}", "APP"));
    CHECK(offers("Section \"A\"\n ${If} ${Is|", "IsWindows}"));
    CHECK(!offers("Section \"A\"\n ${If} ${|", "EndIf}"));
}

TEST_CASE("completion: arguments that are one of a few words")
{
    CHECK(offers("Page |", "custom"));
    CHECK(offers("Page cu|", "custom"));
    CHECK(offers("Page custom \"a\"\n Field ch|", "check"));
    CHECK(offers("Var ONE\nPage custom \"a\"\n Field check |", "ONE"));
    CHECK(offers("Page custom \"a\"\n Field check ONE \"1\"\n Field text T \"t\" /if |", "ONE"));
    CHECK(offers("Function Check\nFunctionEnd\nSection \"A\"\n Call |", "Check"));
    CHECK(offers("RequestExecutionLevel |", "admin"));
    CHECK(offers("Function .on|", ".onInit"));
    CHECK(offers("Section \"A\"\n WriteRegStr |", "HKCU"));
}

TEST_CASE("completion: nothing in comments and texts")
{
    CHECK(at("; Pro|").words.empty());
    CHECK(at("/* a\nPro|").words.empty());
    CHECK(at("Name \"Pro|").words.empty());
    CHECK(at("|").length == 0);
    CHECK(Completion::at(u"", 10).length == 0);
}

TEST_CASE("completion: every word of an editor's list is one the compiler knows")
{
    using updraft::uds::OpTable;
    using updraft::uds::ScriptWords;

    for (const auto* list : { &ScriptWords::directives(), &ScriptWords::blockWords() })
    {
        for (const std::string& w : *list)
        {
            INFO(w);
            CHECK((OpTable::isControl(updraft::base::Text::lower(w)) || w == "LangString"));
        }
    }
}
