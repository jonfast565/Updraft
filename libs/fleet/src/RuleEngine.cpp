#include "updraft/fleet/RuleEngine.h"

#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/fleet/RuleSchema.h"

#include <algorithm>
#include <charconv>
#include <functional>
#include <map>

namespace updraft::fleet {

using base::Json;

namespace {

// How a fact or rule value compares: as a number when it reads as one, otherwise as text.
class Value {
public:
    static std::string text(const Json &v) { return RuleParser::valueText(v); }

    static std::optional<double> number(const Json &v)
    {
        if (v.isNumber()) return v.asNumber();
        if (v.isBool()) return v.asBool() ? 1.0 : 0.0;
        if (v.isString()) return parse(v.asString());
        return std::nullopt;
    }

    // <0, 0 or >0.
    static int compare(const Json &a, const Json &b)
    {
        const auto da = number(a), db = number(b);
        if (da && db) return *da < *db ? -1 : (*da > *db ? 1 : 0);
        return text(a).compare(text(b));
    }

    // Bool facts compare as "true"/"false" text so a rule value of true matches a fact of true.
    static Json normalized(const Json &v) { return v.isBool() ? Json(v.asBool() ? "true" : "false") : v; }

private:
    static std::optional<double> parse(std::string_view s)
    {
        const std::string t = base::Text::trimmedUnicode(s);
        std::string_view body = t;
        if (!body.empty() && body.front() == '+') body.remove_prefix(1);
        double d = 0;
        const auto [end, ec] = std::from_chars(body.data(), body.data() + body.size(), d);
        if (body.empty() || ec != std::errc() || end != body.data() + body.size()) return std::nullopt;
        return d;
    }
};

using Check = std::function<bool(const Json &fact, const Json &want)>;

template <class Pred> bool versionCompare(const Json &fact, const Json &want, Pred pred)
{
    const auto f = base::Version::parse(Value::text(fact));
    const auto w = base::Version::parse(Value::text(want));
    return f && w && pred(base::Version::compare(*f, *w));
}

bool textCheck(const Json &fact, const Json &want, bool prefix)
{
    const std::string f = base::Text::lower(Value::text(fact)), w = base::Text::lower(Value::text(want));
    return prefix ? f.rfind(w, 0) == 0 : f.find(w) != std::string::npos;
}

const std::map<RuleOp, Check> &checks()
{
    using V = Value;
    static const std::map<RuleOp, Check> table = {
        {RuleOp::Eq, [](const Json &f, const Json &w) { return V::compare(V::normalized(f), V::normalized(w)) == 0; }},
        {RuleOp::Ne, [](const Json &f, const Json &w) { return V::compare(V::normalized(f), V::normalized(w)) != 0; }},
        {RuleOp::Lt, [](const Json &f, const Json &w) { return V::compare(f, w) < 0; }},
        {RuleOp::Le, [](const Json &f, const Json &w) { return V::compare(f, w) <= 0; }},
        {RuleOp::Gt, [](const Json &f, const Json &w) { return V::compare(f, w) > 0; }},
        {RuleOp::Ge, [](const Json &f, const Json &w) { return V::compare(f, w) >= 0; }},
        {RuleOp::VersionGe, [](const Json &f, const Json &w) { return versionCompare(f, w, [](int c) { return c >= 0; }); }},
        {RuleOp::VersionLt, [](const Json &f, const Json &w) { return versionCompare(f, w, [](int c) { return c < 0; }); }},
        {RuleOp::VersionGt, [](const Json &f, const Json &w) { return versionCompare(f, w, [](int c) { return c > 0; }); }},
        {RuleOp::VersionLe, [](const Json &f, const Json &w) { return versionCompare(f, w, [](int c) { return c <= 0; }); }},
        {RuleOp::Contains, [](const Json &f, const Json &w) { return textCheck(f, w, false); }},
        {RuleOp::StartsWith, [](const Json &f, const Json &w) { return textCheck(f, w, true); }},
    };
    return table;
}

std::string wantText(const Condition &r)
{
    static const std::map<RuleOp, const char *> prefix = {
        {RuleOp::Eq, "= "}, {RuleOp::Ne, "not "}, {RuleOp::Lt, "< "}, {RuleOp::Le, "<= "}, {RuleOp::Gt, "> "}, {RuleOp::Ge, ">= "},
        {RuleOp::VersionGe, "version >= "}, {RuleOp::VersionLt, "version < "}, {RuleOp::VersionGt, "version > "}, {RuleOp::VersionLe, "version <= "},
        {RuleOp::Contains, "containing "}, {RuleOp::StartsWith, "starting with "},
    };
    if (r.op == RuleOp::Present) return "reported";
    if (r.op == RuleOp::Absent) return "not reported";
    return prefix.at(r.op) + Value::text(r.value);
}

bool passes(const Condition &r, bool has, const Json &fact)
{
    if (r.op == RuleOp::Present) return has;
    if (r.op == RuleOp::Absent) return !has;
    return checks().at(r.op)(fact, r.value);
}

// Three-valued logic: a Fail decides "and", a Pass decides "or"; otherwise any Unknown leaves the answer Unknown.
// Evidence is the evidence of the parts that decided the answer.
Finding combine(const std::vector<Finding> &parts, Verdict decisive)
{
    const auto evidenceOf = [&](auto keep) {
        std::vector<std::string> why;
        for (const Finding &p : parts) if (keep(p)) why.push_back(p.evidence);
        return base::Text::join(why, "; ");
    };
    const auto is = [](Verdict v) { return [v](const Finding &p) { return p.verdict == v; }; };
    const auto any = [&](Verdict v) { return std::any_of(parts.begin(), parts.end(), is(v)); };
    Finding f;
    if (any(decisive)) return {{}, decisive, evidenceOf(is(decisive))};
    if (any(Verdict::Unknown)) return {{}, Verdict::Unknown, evidenceOf(is(Verdict::Unknown))};
    f.verdict = decisive == Verdict::Fail ? Verdict::Pass : Verdict::Fail;
    f.evidence = evidenceOf([](const Finding &) { return true; });
    return f;
}

} // namespace

// The agent reported that it could not find out: Unknown whatever the rule asks, with the agent's reason if it gave one.
static Finding undetermined(const std::string &key, const Json &facts)
{
    const Json *reason = facts.object().find(key + ".reason");
    return {{}, Verdict::Unknown, key + " = unknown" + (reason && reason->isString() ? " (" + reason->asString() + ")" : std::string())};
}

// One condition against the machine's facts: Unknown when the fact is not reported (except for exists/missing tests).
Finding RuleEngine::evaluateCondition(const Condition &c, const Json &facts)
{
    const Json *fact = facts.isObject() ? facts.object().find(c.fact) : nullptr;
    const bool absenceRule = c.op == RuleOp::Absent || c.op == RuleOp::Present;
    if (!fact && !absenceRule) return {{}, Verdict::Unknown, c.fact + " not reported"};
    if (fact && RuleSchema::saysUnknown(c.fact, *fact)) return undetermined(c.fact, facts);
    Finding f;
    f.verdict = passes(c, fact != nullptr, fact ? *fact : Json()) ? Verdict::Pass : Verdict::Fail;
    f.evidence = fact ? c.fact + " = " + Value::text(*fact) + " (needs " + wantText(c) + ")" : c.fact + " not reported (needs " + wantText(c) + ")";
    return f;
}

Finding RuleEngine::evaluateExpr(const Json &node, const Json &facts)
{
    const auto kids = [&](const char *key) {
        std::vector<Finding> out;
        for (const Json &k : node[key].array()) out.push_back(evaluateExpr(k, facts));
        return out;
    };
    if (node.contains("all")) return combine(kids("all"), Verdict::Fail);
    if (node.contains("any")) return combine(kids("any"), Verdict::Pass);
    if (node.contains("not")) {
        Finding f = evaluateExpr(node["not"], facts);
        if (f.verdict == Verdict::Pass) f.verdict = Verdict::Fail;
        else if (f.verdict == Verdict::Fail) f.verdict = Verdict::Pass;
        return f;
    }
    const auto c = RuleParser::conditionFromJson(node);
    return c ? evaluateCondition(*c, facts) : Finding{};   // an invalid node is Unknown, never Pass
}

Finding RuleEngine::evaluate(const ComplianceRule &rule, const Json &facts, const std::vector<std::string> &hostGroups)
{
    if (!rule.hostGroup.empty() && std::find(hostGroups.begin(), hostGroups.end(), rule.hostGroup) == hostGroups.end())
        return {rule.id, Verdict::NotApplicable, {}};
    Finding f = rule.hasExpr() ? evaluateExpr(rule.expr, facts) : evaluateCondition(rule, facts);
    f.ruleId = rule.id;
    return f;
}

std::vector<Finding> RuleEngine::evaluateAll(const std::vector<ComplianceRule> &rules, const Json &facts, const std::vector<std::string> &hostGroups)
{
    std::vector<Finding> out;
    out.reserve(rules.size());
    for (const ComplianceRule &r : rules) out.push_back(evaluate(r, facts, hostGroups));
    return out;
}

double RuleEngine::passRate(const std::vector<Finding> &findings)
{
    int applicable = 0, pass = 0;
    for (const Finding &f : findings) {
        if (f.verdict == Verdict::NotApplicable) continue;
        ++applicable;
        if (f.verdict == Verdict::Pass) ++pass;
    }
    return applicable == 0 ? -1.0 : double(pass) / applicable;
}

std::string RuleEngine::verdictLabel(Verdict v)
{
    switch (v) {
    case Verdict::Pass: return "Compliant";
    case Verdict::Fail: return "Non-compliant";
    case Verdict::Unknown: return "Unknown";
    case Verdict::NotApplicable: return "Not applicable";
    }
    return {};
}

} // namespace updraft::fleet
