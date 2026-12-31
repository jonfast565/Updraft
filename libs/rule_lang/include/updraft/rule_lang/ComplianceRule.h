// +--------------------------------------------------------------------------------------------------+
// | File:        ComplianceRule.h                                                                    |
// | Description: A condition (fact/op/value), or when `expr` is set a tree of them, optionally       |
// |              limited to machines in a host group (empty = everyone).                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/rule_lang/Condition.h"
#include "updraft/rule_lang/Export.h"
#include "updraft/rule_lang/RuleFix.h"

#include <optional>
#include <string>

namespace updraft::fleet
{

// A condition (fact/op/value), or when `expr` is set a tree of them, optionally limited to machines in a host group
// (empty = everyone). `expr` nodes: {"all":[node...]}, {"any":[node...]}, {"not":node}, or a leaf
// {"fact","op","value"}.
struct UPDRAFT_RULE_LANG_EXPORT ComplianceRule : Condition
{
    static constexpr int kMaxDepth = 8;
    static constexpr int kMaxLeaves = 32;
    std::string id;        // [a-z0-9._-]{1,40}
    std::string title;     // shown in the console, at most 120 characters
    std::string hostGroup; // scope; empty = all machines
    base::Json expr;       // null = the single condition above
    std::optional<RuleFix> fix;
    std::optional<std::string>
        // set: a computer that fails it says so to whoever sits there, with this advice (FleetAdvice; may be empty)
        notice;

    bool hasExpr() const { return expr.isObject(); }
};

} // namespace updraft::fleet
