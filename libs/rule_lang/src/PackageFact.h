// +--------------------------------------------------------------------------------------------------+
// | File:        PackageFact.h                                                                       |
// | Description: What the agent said about an OS package.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/rule_lang/Condition.h"

namespace updraft::fleet
{

// What the agent said about an OS package. It sends the version of an installed one, and otherwise why there is none.
class PackageFact
{
public:
    static constexpr std::string_view kVersion = ".version";
    static constexpr std::string_view kState = ".state";

    // The fact a rule reads. A package with a version is installed; the agent does not send that twice.
    static std::optional<base::Json> read(const std::string& key, const base::Json& facts);

    // No version because the agent could not find out, which is not the same as "not installed".
    static bool undetermined(const std::string& key, const base::Json& facts)
    {
        return is(key, kVersion) && !facts.contains(key) && facts[other(key, kVersion, kState)].asString() == "unknown";
    }

    // "1.10" and "1.1" are the same number and different versions.
    static bool textual(const Condition& c)
    {
        return is(c.fact, kVersion) && (c.op == RuleOp::Eq || c.op == RuleOp::Ne);
    }

    // nullopt when the two versions have no order there: another package manager, or not a version.
    static std::optional<bool> passes(const Condition& c, const base::Json& fact, const base::Json& facts);

    static bool ordered(RuleOp op)
    {
        return op == RuleOp::PackageGe || op == RuleOp::PackageLt || op == RuleOp::PackageGt || op == RuleOp::PackageLe;
    }

private:
    static bool is(const std::string& key, std::string_view end)
    {
        return key.starts_with("package.") && key.ends_with(end);
    }

    static std::string other(const std::string& key, std::string_view from, std::string_view to)
    {
        return key.substr(0, key.size() - from.size()) + std::string(to);
    }
};

} // namespace updraft::fleet
