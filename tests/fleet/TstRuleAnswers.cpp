// Every operator of a compliance rule on every pair of these values gives the answer in rule-answers.txt: whether a
// machine passes must not change by accident.
#include "support/AnswerFile.h"
#include "support/Test.h"
#include "updraft/base/Json.h"
#include "updraft/rule_lang/Condition.h"
#include "updraft/rule_lang/Finding.h"
#include "updraft/rule_lang/RuleEngine.h"
#include "updraft/rule_lang/RuleParser.h"

#include <string>

using namespace updraft;

namespace
{

// JSON literals, as facts arrive from agents and values from rule documents.
const char* const kValues[] =
{
    R"("12")",
    R"(" 12 ")",
    R"("+12")",
    R"("1e3")",
    R"("12abc")",
    R"("")",
    R"("inf")",
    R"("nan")",
    R"("0x10")",
    R"("14.2")",
    R"("14.10")",
    R"("1.4.0")",
    R"("1.10.0")",
    R"("2.0.0-beta.1")",
    R"("abc")",
    R"("ABC")",
    R"("Über")",
    R"("über")",
    R"("｡")",
    R"("😀")",
    R"("Ａ")",
    R"("true")",
    R"("false")",
    "\"\u00A012\"",
    "\"12\u3000\"",
    ("\"\u2028"
     "12\""),
    R"("10")",
    R"("-5")",
    R"("ubuntu 22.04")",
    "10",
    "10.5",
    "0.1",
    "1e15",
    "1e16",
    "-0",
    "0",
    "-5",
    "12",
    "1234567.25",
    "1e-7",
    "true",
    "false",
    "null",
};

const fleet::RuleOp kOps[] =
{
    fleet::RuleOp::Eq, fleet::RuleOp::Ne, fleet::RuleOp::Lt, fleet::RuleOp::Le, fleet::RuleOp::Gt, fleet::RuleOp::Ge,
    fleet::RuleOp::VersionGe, fleet::RuleOp::VersionLt, fleet::RuleOp::VersionGt, fleet::RuleOp::VersionLe,
    fleet::RuleOp::Present, fleet::RuleOp::Absent, fleet::RuleOp::Contains, fleet::RuleOp::StartsWith,
};

}

class TstRuleAnswers
{
public:
    void everyOperatorOnEveryPair()
    {
        std::string text = "# fact, value of the rule, and P(ass), F(ail) or U(nknown) for:";

        for (const fleet::RuleOp op : kOps)
        {
            text += " " + fleet::RuleParser::opName(op);
        }

        text += "\n";

        for (const char* fact : kValues)
        {
            for (const char* want : kValues)
            {
                text += std::string(fact) + "\t" + want + "\t";

                for (const fleet::RuleOp op : kOps)
                {
                    text += letter(ask(fact, want, op).verdict);
                }

                text += "\n";
            }
        }

        text += "# what the console shows as the reason\n";

        for (const char* value : kValues)
        {
            for (const fleet::RuleOp op : kOps)
            {
                text += ask(value, value, op).evidence + "\n";
            }
        }

        test::AnswerFile::compare(FLEET_RULE_ANSWERS, text);
    }

    void aFactNobodyReportedIsUnknown()
    {
        for (const fleet::RuleOp op : kOps)
        {
            const fleet::Finding finding =
                fleet::RuleEngine::evaluateCondition({ "f", op, base::Json("1") }, base::Json(base::Json::Object{}));
            const fleet::Verdict want = op == fleet::RuleOp::Present  ? fleet::Verdict::Fail
                                        : op == fleet::RuleOp::Absent ? fleet::Verdict::Pass
                                                                      : fleet::Verdict::Unknown;

            REQUIRE_MESSAGE(finding.verdict == want, finding.evidence);
        }
    }

private:
    static fleet::Finding ask(const char* fact, const char* want, fleet::RuleOp op)
    {
        return fleet::RuleEngine::evaluateCondition({ "f", op, value(want) }, base::Json().set("f", value(fact)));
    }

    static base::Json value(const char* literal) { return (*base::Json::parse(std::string("[") + literal + "]"))[0]; }

    static char letter(fleet::Verdict v)
    {
        return v == fleet::Verdict::Pass      ? 'P'
               : v == fleet::Verdict::Fail    ? 'F'
               : v == fleet::Verdict::Unknown ? 'U'
                                              : '?';
    }
};

UPDRAFT_CASE(TstRuleAnswers, everyOperatorOnEveryPair)
UPDRAFT_CASE(TstRuleAnswers, aFactNobodyReportedIsUnknown)
