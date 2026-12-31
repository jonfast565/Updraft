#include "Lang.h"

#include "Compl.h"
#include "Parsed.h"
#include "support/ListOps.h"
#include "Tok.h"
#include "updraft/rule_lang/Completion.h"
#include "updraft/rule_lang/Diagnostic.h"
#include "updraft/rule_lang/RuleCompletion.h"
#include "updraft/rule_lang/RuleLanguage.h"
#include "updraft/rule_lang/RuleSchema.h"
#include "updraft/rule_lang/Token.h"

#include <cassert>
#include <string>
#include <vector>

using namespace updraft::fleet;

Parsed Lang::parse(const std::string& t)
{
    const auto parsed = RuleLanguage::parse(t);
    Parsed otherParsed;
    otherParsed.rules = std::vector<ComplianceRule>(parsed.rules.begin(), parsed.rules.end());

    for (const Diagnostic& d : parsed.errors)
    {
        ::updraft::test::ListOps::append(otherParsed.errors, { diag(d) });
    }

    return otherParsed;
}

std::vector<Tok> Lang::tokenize(const std::string& t)
{
    std::vector<Tok> out;

    for (const Token& k : RuleLanguage::tokenize(t))
    {
        ::updraft::test::ListOps::append(out,
        {
            Tok
            {
            k.kind,
            k.offset,
            k.length,
            k.text
            }
        });
    }

    return out;
}

std::string Lang::print(const std::vector<ComplianceRule>& rules, std::vector<std::string>* unwritable)
{
    std::vector<std::string> skipped;
    const std::string print = RuleLanguage::print(std::vector<ComplianceRule>(rules.begin(), rules.end()), &skipped);

    if (unwritable)
    {
        for (const auto& id : skipped)
        {
            ::updraft::test::ListOps::append(*unwritable, { id });
        }
    }

    return print;
}

Compl Lang::complete(const std::string& before)
{
    const Completion completion = RuleCompletion::at(before);
    Compl out;

    for (const auto& i : completion.items)
    {
        ::updraft::test::ListOps::append(out.items, { i });
    }

    out.prefixLength = completion.prefixLength;
    return out;
}

std::vector<std::string> Lang::keywords()
{
    std::vector<std::string> list;

    for (const auto& k : RuleSchema::keywords())
    {
        ::updraft::test::ListOps::append(list, { k });
    }

    return list;
}
