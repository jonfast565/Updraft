#include "updraft/rule_lang/RuleEngine.h"

#include "PackageFact.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/rule_lang/Finding.h"
#include "updraft/rule_lang/MachineTags.h"
#include "updraft/rule_lang/PackageVersion.h"
#include "updraft/rule_lang/RuleParser.h"
#include "updraft/rule_lang/RuleSchema.h"
#include "updraft/rule_lang/Verdict.h"
#include "Value.h"

#include <algorithm>
#include <functional>
#include <map>

namespace updraft::fleet
{

using base::Json;

namespace
{

using Check = std::function<bool(const Json& fact, const Json& want)>;

template <class Pred>
bool versionCompare(const Json& fact, const Json& want, Pred pred)
{
    const auto version = base::Version::parse(Value::text(fact));
    const auto parsedVersion = base::Version::parse(Value::text(want));

    return version && parsedVersion && pred(base::Version::compare(*version, *parsedVersion));
}

bool textCheck(const Json& fact, const Json& want, bool prefix)
{
    const std::string lower = base::Text::lower(Value::text(fact));
    const std::string text = base::Text::lower(Value::text(want));

    return prefix ? lower.rfind(text, 0) == 0 : lower.find(text) != std::string::npos;
}

const std::map<RuleOp, Check>& checks()
{
    using V = Value;

    static const std::map<RuleOp, Check> table =
    {
        {
            RuleOp::Eq,
            [](const Json& f, const Json& w)
            {
                return V::compare(V::normalized(f), V::normalized(w)) == 0;
            }
        },
        {
            RuleOp::Ne,
            [](const Json& f, const Json& w)
            {
                return V::compare(V::normalized(f), V::normalized(w)) != 0;
            }
        },
        {
            RuleOp::Lt,
            [](const Json& f, const Json& w)
            {
                return V::compare(f, w) < 0;
            }
        },
        {
            RuleOp::Le,
            [](const Json& f, const Json& w)
            {
                return V::compare(f, w) <= 0;
            }
        },
        {
            RuleOp::Gt,
            [](const Json& f, const Json& w)
            {
                return V::compare(f, w) > 0;
            }
        },
        {
            RuleOp::Ge,
            [](const Json& f, const Json& w)
            {
                return V::compare(f, w) >= 0;
            }
        },
        {
            RuleOp::VersionGe,
            [](const Json& f, const Json& w)
            {
                const auto pred = [](int c)
                {
                    return c >= 0;
                };

                return versionCompare(f, w, pred);
            }
        },
        {
            RuleOp::VersionLt,
            [](const Json& f, const Json& w)
            {
                const auto pred = [](int c)
                {
                    return c < 0;
                };

                return versionCompare(f, w, pred);
            }
        },
        {
            RuleOp::VersionGt,
            [](const Json& f, const Json& w)
            {
                const auto pred = [](int c)
                {
                    return c > 0;
                };

                return versionCompare(f, w, pred);
            }
        },
        {
            RuleOp::VersionLe,
            [](const Json& f, const Json& w)
            {
                const auto pred = [](int c)
                {
                    return c <= 0;
                };

                return versionCompare(f, w, pred);
            }
        },
        {
            RuleOp::Contains,
            [](const Json& f, const Json& w)
            {
                return textCheck(f, w, false);
            }
        },
        {
            RuleOp::StartsWith,
            [](const Json& f, const Json& w)
            {
                return textCheck(f, w, true);
            }
        },
    };

    return table;
}

bool passes(const Condition& r, bool has, const Json& fact)
{
    if (r.op == RuleOp::Present)
    {
        return has;
    }

    if (r.op == RuleOp::Absent)
    {
        return !has;
    }

    return checks().at(r.op)(fact, r.value);
}

}

std::string RuleEngine::wantText(const Condition& r)
{
    static const std::map<RuleOp, const char*> prefix =
    {
        {
            RuleOp::Eq,
            "= "
        },
        {
            RuleOp::Ne,
            "not "
        },
        {
            RuleOp::Lt,
            "< "
        },
        {
            RuleOp::Le,
            "<= "
        },
        {
            RuleOp::Gt,
            "> "
        },
        {
            RuleOp::Ge,
            ">= "
        },
        {
            RuleOp::VersionGe,
            "version >= "
        },
        {
            RuleOp::VersionLt,
            "version < "
        },
        {
            RuleOp::VersionGt,
            "version > "
        },
        {
            RuleOp::VersionLe,
            "version <= "
        },
        {
            RuleOp::PackageGe,
            "version >= "
        },
        {
            RuleOp::PackageLt,
            "version < "
        },
        {
            RuleOp::PackageGt,
            "version > "
        },
        {
            RuleOp::PackageLe,
            "version <= "
        },
        {
            RuleOp::Contains,
            "containing "
        },
        {
            RuleOp::StartsWith,
            "starting with "
        },
    };

    if (r.op == RuleOp::Present)
    {
        return "reported";
    }

    if (r.op == RuleOp::Absent)
    {
        return "not reported";
    }

    return prefix.at(r.op) + Value::text(r.value);
}

// Three-valued logic: a Fail decides "and", a Pass decides "or"; otherwise any Unknown leaves the answer Unknown.
// Evidence is the evidence of the parts that decided the answer.
Finding RuleEngine::combine(const std::vector<Finding>& parts, Verdict decisive)
{
    const auto evidenceOf = [&](auto keep)
    {
        std::vector<std::string> why;

        for (const Finding& p : parts)
        {
            if (keep(p))
            {
                why.push_back(p.evidence);
            }
        }

        return base::Text::join(why, "; ");
    };

    const auto is = [](Verdict v)
    {
        return [v](const Finding& p)
        {
            return p.verdict == v;
        };
    };

    const auto any = [&](Verdict v)
    {
        return std::any_of(parts.begin(), parts.end(), is(v));
    };

    Finding finding;

    if (any(decisive))
    {
        return { {}, decisive, evidenceOf(is(decisive)) };
    }

    if (any(Verdict::Unknown))
    {
        return { {}, Verdict::Unknown, evidenceOf(is(Verdict::Unknown)) };
    }

    finding.verdict = decisive == Verdict::Fail ? Verdict::Pass : Verdict::Fail;

    const auto isAny = [](const Finding&)
    {
        return true;
    };

    finding.evidence = evidenceOf(isAny);
    return finding;
}

// The agent reported that it could not find out: Unknown whatever the rule asks, with the agent's reason if it gave
// one.
static Finding undetermined(const std::string& key, const Json& facts)
{
    const Json* reason = facts.object().find(key + ".reason");
    return
    {
        {},
        Verdict::Unknown,
        key + " = unknown" + (reason && reason->isString() ? " (" + reason->asString() + ")" : std::string())
    };
}

// One condition against the machine's facts: Unknown when the fact is not reported (except for exists/missing tests).
Finding RuleEngine::evaluateCondition(const Condition& c, const Json& facts)
{
    const std::optional<Json> fact = PackageFact::read(c.fact, facts);

    if (facts.isObject() && PackageFact::undetermined(c.fact, facts))
    {
        return { {}, Verdict::Unknown, c.fact + " = unknown" };
    }

    const bool absenceRule = c.op == RuleOp::Absent || c.op == RuleOp::Present;

    if (!fact && !absenceRule && MachineTags::isFact(c.fact))
    {
        return evaluateCondition(c, Json().set(c.fact, false)); // the server knows every tag
    }

    if (!fact && !absenceRule)
    {
        return { {}, Verdict::Unknown, c.fact + " not reported" };
    }

    if (fact && RuleSchema::saysUnknown(c.fact, *fact))
    {
        return undetermined(c.fact, facts);
    }

    Finding finding;

    if (PackageFact::ordered(c.op))
    {
        const auto pass = PackageFact::passes(c, *fact, facts);

        if (!pass)
        {
            return
            {
                {},
                Verdict::Unknown,
                c.fact + " = " + Value::text(*fact) + " cannot be compared with " + Value::text(c.value)
            };
        }

        finding.verdict = *pass ? Verdict::Pass : Verdict::Fail;
    }
    else if (fact && PackageFact::textual(c))
    {
        finding.verdict =
            (Value::text(*fact) == Value::text(c.value)) == (c.op == RuleOp::Eq) ? Verdict::Pass : Verdict::Fail;
    }
    else
    {
        finding.verdict = passes(c, fact.has_value(), fact ? *fact : Json()) ? Verdict::Pass : Verdict::Fail;
    }

    finding.evidence = fact ? c.fact + " = " + Value::text(*fact) + " (needs " + wantText(c) + ")"
                            : c.fact + " not reported (needs " + wantText(c) + ")";
    return finding;
}

Finding RuleEngine::evaluateExpr(const Json& node, const Json& facts)
{
    const auto kids = [&](const char* key)
    {
        std::vector<Finding> out;

        for (const Json& k : node[key].array())
        {
            out.push_back(evaluateExpr(k, facts));
        }

        return out;
    };

    if (node.contains("all"))
    {
        return combine(kids("all"), Verdict::Fail);
    }

    if (node.contains("any"))
    {
        return combine(kids("any"), Verdict::Pass);
    }

    if (node.contains("not"))
    {
        Finding finding = evaluateExpr(node["not"], facts);

        if (finding.verdict == Verdict::Pass)
        {
            finding.verdict = Verdict::Fail;
        }
        else if (finding.verdict == Verdict::Fail)
        {
            finding.verdict = Verdict::Pass;
        }

        return finding;
    }

    const auto condition = RuleParser::conditionFromJson(node);

    return condition ? evaluateCondition(*condition, facts) : Finding{}; // an invalid node is Unknown, never Pass
}

Finding RuleEngine::evaluate(const ComplianceRule& rule, const Json& facts, const std::vector<std::string>& hostGroups)
{
    if (!rule.hostGroup.empty() && std::find(hostGroups.begin(), hostGroups.end(), rule.hostGroup) == hostGroups.end())
    {
        return { rule.id, Verdict::NotApplicable, {} };
    }

    Finding finding = rule.hasExpr() ? evaluateExpr(rule.expr, facts) : evaluateCondition(rule, facts);
    finding.ruleId = rule.id;

    return finding;
}

std::vector<Finding> RuleEngine::evaluateAll(const std::vector<ComplianceRule>& rules, const Json& facts,
                                             const std::vector<std::string>& hostGroups)
{
    std::vector<Finding> out;

    out.reserve(rules.size());

    for (const ComplianceRule& r : rules)
    {
        out.push_back(evaluate(r, facts, hostGroups));
    }

    return out;
}

double RuleEngine::passRate(const std::vector<Finding>& findings)
{
    int applicable = 0;
    int pass = 0;

    for (const Finding& f : findings)
    {
        if (f.verdict == Verdict::NotApplicable)
        {
            continue;
        }

        ++applicable;

        if (f.verdict == Verdict::Pass)
        {
            ++pass;
        }
    }

    return applicable == 0 ? -1.0 : double(pass) / applicable;
}

std::string RuleEngine::verdictLabel(Verdict v)
{
    switch (v)
    {
    case Verdict::Pass:
        return "Compliant";
    case Verdict::Fail:
        return "Non-compliant";
    case Verdict::Unknown:
        return "Unknown";
    case Verdict::NotApplicable:
        return "Not applicable";
    case Verdict::Excepted:
        return "Excepted";
    }

    return {};
}

} // namespace updraft::fleet
