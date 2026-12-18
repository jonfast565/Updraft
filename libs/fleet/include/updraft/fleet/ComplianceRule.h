#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/base/Json.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::fleet {

enum class RuleOp { Eq, Ne, Lt, Le, Gt, Ge, VersionGe, VersionLt, Present, Absent, VersionGt, VersionLe, Contains, StartsWith };

// One test of one fact: "fact <op> value".
struct Condition {
    std::string fact;    // fact key, e.g. "agent.version", "product.acme.installed"
    RuleOp op = RuleOp::Eq;
    base::Json value;    // string, number or bool; null for Present/Absent
};

// A condition (fact/op/value), or when `expr` is set a tree of them, optionally limited to machines in a host group
// (empty = everyone). `expr` nodes: {"all":[node...]}, {"any":[node...]}, {"not":node}, or a leaf {"fact","op","value"}.
struct UPDRAFT_FLEET_EXPORT ComplianceRule : Condition {
    static constexpr int kMaxDepth = 8;
    static constexpr int kMaxLeaves = 32;
    std::string id;          // [a-z0-9._-]{1,40}
    std::string title;       // shown in the console, at most 120 characters
    std::string hostGroup;   // scope; empty = all machines
    base::Json expr;         // null = the single condition above

    bool hasExpr() const { return expr.isObject(); }
};

// Rules come from an admin-edited JSON document, so parsing validates every field and rejects the whole rule on any
// problem (with a reason) instead of guessing.
class UPDRAFT_FLEET_EXPORT RuleParser {
public:
    static std::optional<Condition> conditionFromJson(const base::Json &o, std::string *why = nullptr);
    static base::Json conditionToJson(const Condition &c);
    static bool validExpr(const base::Json &node, int depth, int *leaves, std::string *why);
    static std::optional<ComplianceRule> fromJson(const base::Json &o, std::string *why = nullptr);
    static base::Json toJson(const ComplianceRule &r);
    static std::string opName(RuleOp op);
    static std::optional<RuleOp> opFromName(std::string_view name);
    // A rule value or fact as text: strings as they are, numbers in their shortest form, true/false, "" for anything else.
    static std::string valueText(const base::Json &v);
};

} // namespace updraft::fleet
