#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/Packages.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::fleet
{

enum class RuleOp
{
    Eq,
    Ne,
    Lt,
    Le,
    Gt,
    Ge,
    VersionGe,
    VersionLt,
    Present,
    Absent,
    VersionGt,
    VersionLe,
    Contains,
    StartsWith,
    PackageGe,
    PackageLt,
    PackageGt,
    PackageLe
}; // as the machine's package manager orders versions

// One test of one fact: "fact <op> value".
struct Condition
{
    std::string fact; // fact key, e.g. "agent.version", "product.acme.installed"
    RuleOp op = RuleOp::Eq;
    base::Json value; // string, number or bool; null for Present/Absent
};

// What somebody wrote to put right what a rule finds wrong: a script, or an operation on packages. It is a suggestion: it
// runs only when a person signs it, as any other command, and the server that keeps it can't.
struct RuleFix
{
    static constexpr std::size_t kMaxBody = 16 * 1024;
    std::string interpreter; // one of ScriptLanguages
    std::string script;
    std::optional<Packages> packages = std::nullopt; // set: this instead of a script
};

// A condition (fact/op/value), or when `expr` is set a tree of them, optionally limited to machines in a host group
// (empty = everyone). `expr` nodes: {"all":[node...]}, {"any":[node...]}, {"not":node}, or a leaf {"fact","op","value"}.
struct UPDRAFT_FLEET_EXPORT ComplianceRule : Condition
{
    static constexpr int kMaxDepth = 8;
    static constexpr int kMaxLeaves = 32;
    std::string id;        // [a-z0-9._-]{1,40}
    std::string title;     // shown in the console, at most 120 characters
    std::string hostGroup; // scope; empty = all machines
    base::Json expr;       // null = the single condition above
    std::optional<RuleFix> fix;
    std::optional<std::string>
        notice; // set: a computer that fails it says so to whoever sits there, with this advice (FleetAdvice; may be empty)

    bool hasExpr() const { return expr.isObject(); }
};

// Rules come from an admin-edited JSON document, so parsing validates every field and rejects the whole rule on any
// problem (with a reason) instead of guessing.
class UPDRAFT_FLEET_EXPORT RuleParser
{
public:
    static std::optional<Condition> conditionFromJson(const base::Json& o, std::string* why = nullptr);
    static base::Json conditionToJson(const Condition& c);
    static bool validExpr(const base::Json& node, int depth, int* leaves, std::string* why);
    static std::optional<ComplianceRule> fromJson(const base::Json& o, std::string* why = nullptr);
    static base::Json toJson(const ComplianceRule& r);
    static std::optional<RuleFix> fixFromJson(const base::Json& o, std::string* why = nullptr);
    // The rules ({"rules": [...]}) for somebody who may not read scripts: a fix keeps its language (or its operation) and loses its text (or the names). Such
    // a copy does not parse, so saving it back is refused instead of deleting the scripts.
    static base::Json withoutScripts(const base::Json& rules);
    static std::string opName(RuleOp op);
    static std::optional<RuleOp> opFromName(std::string_view name);
    // A rule value or fact as text: strings as they are, numbers in their shortest form, true/false, "" for anything else.
    static std::string valueText(const base::Json& v);
};

} // namespace updraft::fleet
