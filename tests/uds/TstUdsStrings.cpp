// How scripts compare values and fill in variables. The answers for every pair of values are in answers/values.txt:
// installers in the field rely on them.
#include "support/AnswerFile.h"
#include "support/Test.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Strings.h"

#include <optional>
#include <string>

using updraft::base::Json;
using updraft::uds::Strings;

namespace
{

const char* const kValues[] =
{
    "12",
    " 12",
    "12 ",
    "+12",
    "012",
    "-0",
    "0",
    "-12",
    "0x10",
    "",
    " ",
    "1e3",
    "1.5",
    "9223372036854775807",
    "9223372036854775808",
    "-9223372036854775808",
    "-9223372036854775809",
    "٣",
    "abc",
    "ABC",
    "a",
    "Über",
    "über",
    "\xEF\xBD\xA1",
    "\xF0\x9F\x98\x80",
    "\xEF\xBC\xA1",
    "1.2.0",
    "1.10.0",
    "2.0.0-beta.1",
    "v1.2.0",
    "1.2",
    "\t7\n",
    "++1",
    "+-1",
    "- 1",
    "\u00A012",
    "12\u3000",
    "\u200712",
    ("\u2028"
     "12"),
};

const char* const kOps[] = { "==", "!=", "<", "<=", ">", ">=", "=", "<>" };
const char* const kVersionOps[] = { "V==", "V!=", "V<", "V<=", "V>", "V>=", "V=", "==" };
const char* const kTexts[] =
{
    "",
    "plain",
    "$$",
    "$",
    "a$",
    "$A",
    "$abc_1 tail",
    "$(abc)",
    "$()",
    "$(abc",
    "$(a b)",
    ("$(stra\xC3\x9F"
     ")"),
    "$\\n$\\t$\\\"$\\\\",
    "$\\",
    "$\\x",
    "$\\\xC3\xA9",
    "x\\y",
    "$-",
    "$\xC3\xA9",
    "$UNKNOWN",
    "$known$KNOWN",
    "\xF0\x9F\x98\x80$A\xF0\x9F\x98\x80",
    "$(A)$(B)",
    "$$A",
};

}

class TstUdsStrings
{
public:
    void everyPairOfValues()
    {
        std::string text =
            "# a, b, and yes (+), no (-) or no version (.) for: == != < <= > >= = <> | V== V!= V< V<= V> V>= V= ==\n";

        for (const char* a : kValues)
        {
            for (const char* b : kValues)
            {
                text += Json(a).dump() + "\t" + Json(b).dump() + "\t";

                for (const char* op : kOps)
                {
                    text += Strings::compareValues(op, a, b) ? '+' : '-';
                }

                text += '|';

                for (const char* op : kVersionOps)
                {
                    const auto answer = Strings::compareVersions(op, a, b);

                    text += !answer ? '.' : *answer ? '+' : '-';
                }

                text += '\n';
            }
        }

        updraft::test::AnswerFile::compare(UDS_ANSWERS "/values.txt", text);
    }

    // What becomes of a text with $ in it: filled in, taken literally, the names in it, and what is wrong with it.
    void variablesInText()
    {
        std::string text =
            "# text, filled in or why not, as a literal, whether it has variables, the names, what a check says\n";

        for (const char* t : kTexts)
        {
            std::string error;
            std::string complaint;
            std::string names;
            const auto filled = Strings::interpolate(t, lookup, &error);
            const auto literal = Strings::unescapeLiteral(t);

            const auto onVar = [&](const std::string& name)
            {
                names += name + " ";
                return name != "UNKNOWN";
            };

            const bool good = Strings::validateInterpolation(t, onVar, &complaint);

            text += Json(t).dump() + "\t" + (filled ? Json(*filled).dump() : error) + "\t" +
                    (literal ? Json(*literal).dump() : "-") + "\t" + (Strings::hasVariables(t) ? "yes" : "no") + "\t" +
                    names + "\t" + (good ? "good" : "bad: " + complaint) + "\n";
        }

        updraft::test::AnswerFile::compare(UDS_ANSWERS "/variables.txt", text);
    }

    void bothSlashesArePaths()
    {
        UPDRAFT_COMPARE(Strings::normalizePath("a\\b/c"), std::string("a/b/c"));
        UPDRAFT_COMPARE(Strings::normalizePath("\\\\server\\share"), std::string("//server/share"));
        UPDRAFT_COMPARE(Strings::normalizePath(""), std::string());
    }

private:
    static std::optional<std::string> lookup(const std::string& name)
    {
        return name == "A" || name == "KNOWN" || name == "ABC_1" || name == "ABC"
                   ? std::optional<std::string>("<" + name + ">")
                   : std::nullopt;
    }
};

UPDRAFT_CASE(TstUdsStrings, everyPairOfValues)
UPDRAFT_CASE(TstUdsStrings, variablesInText)
UPDRAFT_CASE(TstUdsStrings, bothSlashesArePaths)
