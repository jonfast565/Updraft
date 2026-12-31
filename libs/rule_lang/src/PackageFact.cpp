#include "PackageFact.h"

#include "updraft/rule_lang/Condition.h"
#include "updraft/rule_lang/PackageVersion.h"

namespace updraft::fleet
{

std::optional<base::Json> PackageFact::read(const std::string& key, const base::Json& facts)
{
    if (!facts.isObject())
    {
        return std::nullopt;
    }

    if (const base::Json* found = facts.object().find(key))
    {
        return *found;
    }

    if (is(key, kState) && facts.contains(other(key, kState, kVersion)))
    {
        return base::Json("installed");
    }

    return std::nullopt;
}

std::optional<bool> PackageFact::passes(const Condition& c, const base::Json& fact, const base::Json& facts)
{
    const auto scheme = PackageVersion::schemeFor(facts["os.package_manager"].asString());
    const auto o = scheme && fact.isString() ? PackageVersion::compare(*scheme, fact.asString(), c.value.asString())
                                             : std::nullopt;

    if (!o)
    {
        return std::nullopt;
    }

    if (c.op == RuleOp::PackageGe)
    {
        return *o >= 0;
    }

    if (c.op == RuleOp::PackageGt)
    {
        return *o > 0;
    }

    return c.op == RuleOp::PackageLt ? *o < 0 : *o <= 0;
}

} // namespace updraft::fleet
