#include "Lang.h"

#include "Compl.h"
#include "Parsed.h"
#include "support/ListOps.h"
#include "Tok.h"
#include "updraft/fleet/Completion.h"
#include "updraft/fleet/Diagnostic.h"
#include "updraft/fleet/RuleCompletion.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/RuleSchema.h"
#include "updraft/fleet/Token.h"

#include <cassert>
#include <string>
#include <vector>

using namespace updraft::fleet;

Parsed Lang::parse(const std::string& t)
{
    const auto r = RuleLanguage::parse(t);
    Parsed p;
    p.rules = std::vector<ComplianceRule>(r.rules.begin(), r.rules.end());

    for (const Diagnostic& d : r.errors)
    {
        ::updraft::test::ListOps::append(p.errors, { diag(d) });
    }

    return p;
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
    const std::string s = RuleLanguage::print(std::vector<ComplianceRule>(rules.begin(), rules.end()), &skipped);

    if (unwritable)
    {
        for (const auto& id : skipped)
        {
            ::updraft::test::ListOps::append(*unwritable, { id });
        }
    }

    return s;
}

Compl Lang::complete(const std::string& before)
{
    const Completion c = RuleCompletion::at(before);
    Compl out;

    for (const auto& i : c.items)
    {
        ::updraft::test::ListOps::append(out.items, { i });
    }

    out.prefixLength = c.prefixLength;
    return out;
}

std::vector<std::string> Lang::keywords()
{
    std::vector<std::string> l;

    for (const auto& k : RuleSchema::keywords())
    {
        ::updraft::test::ListOps::append(l, { k });
    }

    return l;
}
