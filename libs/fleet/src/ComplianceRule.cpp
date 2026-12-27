#include "updraft/fleet/ComplianceRule.h"

#include "updraft/fleet/PackageVersion.h"
#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/base/Text.h"
#include "updraft/model/FleetAdvice.h"
#include "updraft/base/Version.h"

#include <algorithm>
#include <cmath>

namespace updraft::fleet
{

using base::Json;

namespace
{

struct OpName
{
    RuleOp op;
    const char* name;
};

const OpName kOps[] =
{
    {
        RuleOp::Eq,
        "eq"
    },
    {
        RuleOp::Ne,
        "ne"
    },
    {
        RuleOp::Lt,
        "lt"
    },
    {
        RuleOp::Le,
        "le"
    },
    {
        RuleOp::Gt,
        "gt"
    },
    {
        RuleOp::Ge,
        "ge"
    },
    {
        RuleOp::VersionGe,
        "version_ge"
    },
    {
        RuleOp::VersionLt,
        "version_lt"
    },
    {
        RuleOp::Present,
        "present"
    },
    {
        RuleOp::Absent,
        "absent"
    },
    {
        RuleOp::PackageGe,
        "package_ge"
    },
    {
        RuleOp::PackageLt,
        "package_lt"
    },
    {
        RuleOp::PackageGt,
        "package_gt"
    },
    {
        RuleOp::PackageLe,
        "package_le"
    },
    {
        RuleOp::VersionGt,
        "version_gt"
    },
    {
        RuleOp::VersionLe,
        "version_le"
    },
    {
        RuleOp::Contains,
        "contains"
    },
    {
        RuleOp::StartsWith,
        "startswith"
    },
};

bool fail(std::string* why, const char* msg)
{
    if (why)
    {
        *why = msg;
    }

    return false;
}

// Whole-string character rules (a trailing newline never slips through).
class Field
{
public:
    static bool name(std::string_view s, std::size_t max, bool lowerOnly)
    {
        return !s.empty() && s.size() <= max &&
               std::all_of(s.begin(), s.end(),
                           [&](char c)
                           {
                               return allowed(c, lowerOnly);
                           });
    }

    // A fact may hold a package's name, such as libstdc++6.
    static bool fact(std::string_view s)
    {
        return !s.empty() && s.size() <= 80 &&
               std::all_of(s.begin(), s.end(),
                           [](char c)
                           {
                               return c == '+' || allowed(c, false);
                           });
    }

private:
    static bool allowed(char c, bool lowerOnly)
    {
        const bool upper = c >= 'A' && c <= 'Z';
        return (c >= 'a' && c <= 'z') || (upper && !lowerOnly) || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
               c == '-';
    }
};

bool validValue(const Json& v)
{
    if (v.isBool() || v.isNumber())
    {
        return true;
    }

    return v.isString() && base::Text::utf16Length(v.asString()) <= 200;
}

bool isVersionOp(RuleOp op)
{
    return op == RuleOp::VersionGe || op == RuleOp::VersionLt || op == RuleOp::VersionGt || op == RuleOp::VersionLe;
}

bool isPackageOp(RuleOp op)
{
    return op == RuleOp::PackageGe || op == RuleOp::PackageLt || op == RuleOp::PackageGt || op == RuleOp::PackageLe;
}

} // namespace

std::string RuleParser::opName(RuleOp op)
{
    for (const OpName& o : kOps)
    {
        if (o.op == op)
        {
            return o.name;
        }
    }

    return {};
}

std::optional<RuleOp> RuleParser::opFromName(std::string_view name)
{
    for (const OpName& o : kOps)
    {
        if (name == o.name)
        {
            return o.op;
        }
    }

    return std::nullopt;
}

std::string RuleParser::valueText(const Json& v)
{
    if (v.isString())
    {
        return v.asString();
    }

    if (v.isBool())
    {
        return v.asBool() ? "true" : "false";
    }

    if (!v.isNumber())
    {
        return {};
    }

    // integral values print with all their digits (1e15 as 1000000000000000), others in their shortest form
    const double d = v.asNumber();
    if (d == std::floor(d) && std::fabs(d) < 9.2e18)
    {
        return std::to_string(static_cast<long long>(d));
    }

    return v.dump();
}

std::optional<Condition> RuleParser::conditionFromJson(const Json& o, std::string* why)
{
    Condition c;
    c.fact = o["fact"].asString();
    const auto op = opFromName(o["op"].asString());

    if (!Field::fact(c.fact))
    {
        fail(why, "invalid fact key");
        return std::nullopt;
    }

    if (!op)
    {
        fail(why, "unknown operator");
        return std::nullopt;
    }

    c.op = *op;

    if (c.op == RuleOp::Present || c.op == RuleOp::Absent)
    {
        return c;
    }

    if (!validValue(o["value"]))
    {
        fail(why, "rule needs a string, number or bool value");
        return std::nullopt;
    }

    c.value = o["value"];

    if (isVersionOp(c.op) && !base::Version::parse(valueText(c.value)))
    {
        fail(why, "version operators need a semantic version value");
        return std::nullopt;
    }

    if (isPackageOp(c.op) && !(c.value.isString() && PackageVersion::validAnywhere(c.value.asString())))
    {
        fail(why, "package operators need a package version in text");
        return std::nullopt;
    }

    const bool textOp = c.op == RuleOp::Contains || c.op == RuleOp::StartsWith;
    if (textOp && (!c.value.isString() || c.value.asString().empty()))
    {
        fail(why, "text operators need a non-empty text value");
        return std::nullopt;
    }

    return c;
}

Json RuleParser::conditionToJson(const Condition& c)
{
    Json o;
    o.set("fact", c.fact).set("op", opName(c.op));

    if (c.op != RuleOp::Present && c.op != RuleOp::Absent)
    {
        o.set("value", c.value);
    }

    return o;
}

bool RuleParser::validExpr(const Json& node, int depth, int* leaves, std::string* why)
{
    if (depth > ComplianceRule::kMaxDepth)
    {
        return fail(why, "rule is nested too deeply");
    }

    const bool all = node.contains("all"), any = node.contains("any"), no = node.contains("not");

    if (int(all) + int(any) + int(no) > 1 || ((all || any || no) && node.size() != 1))
    {
        return fail(why, "a rule node is exactly one of all, any, not or a condition");
    }

    if (all || any)
    {
        const Json& kids = node[all ? "all" : "any"];

        if (!kids.isArray() || kids.size() < 2)
        {
            return fail(why, "all/any need at least two parts");
        }

        for (const Json& k : kids.array())
        {
            if (!k.isObject() || !validExpr(k, depth + 1, leaves, why))
            {
                return false;
            }
        }

        return true;
    }

    if (no)
    {
        return node["not"].isObject() && validExpr(node["not"], depth + 1, leaves, why);
    }

    if (++*leaves > ComplianceRule::kMaxLeaves)
    {
        return fail(why, "rule has too many conditions");
    }

    return conditionFromJson(node, why).has_value();
}

std::optional<ComplianceRule> RuleParser::fromJson(const Json& o, std::string* why)
{
    ComplianceRule r;
    r.id = o["id"].asString();
    r.title = o["title"].asString();
    r.hostGroup = o["host_group"].asString();
    const std::size_t titleLength = base::Text::utf16Length(r.title);

    if (!Field::name(r.id, 40, true))
    {
        fail(why, "rule id must be 1-40 of a-z 0-9 . _ -");
        return std::nullopt;
    }

    if (titleLength == 0 || titleLength > 120)
    {
        fail(why, "rule title must be 1-120 characters");
        return std::nullopt;
    }

    if (!r.hostGroup.empty() && !Field::name(r.hostGroup, 40, false))
    {
        fail(why, "invalid host group");
        return std::nullopt;
    }

    if (o.contains("fix"))
    {
        r.fix = fixFromJson(o["fix"], why);

        if (!r.fix)
        {
            return std::nullopt;
        }
    }

    if (o.contains("notice"))
    {
        r.notice = o["notice"].asString();

        if (!o["notice"].isString() || !FleetAdvice::validText(*r.notice))
        {
            fail(why, "the advice must be one line of at most 200 characters");
            return std::nullopt;
        }
    }

    if (o.contains("expr"))
    {
        int leaves = 0;
        if (!o["expr"].isObject() || !validExpr(o["expr"], 1, &leaves, why))
        {
            return std::nullopt;
        }

        r.expr = o["expr"];
        return r;
    }

    const auto c = conditionFromJson(o, why);

    if (!c)
    {
        return std::nullopt;
    }

    static_cast<Condition&>(r) = *c;
    return r;
}

Json RuleParser::toJson(const ComplianceRule& r)
{
    Json o;

    if (r.hasExpr())
    {
        o.set("expr", r.expr);
    }
    else
    {
        o = conditionToJson(r);
    }

    o.set("id", r.id).set("title", r.title);

    if (!r.hostGroup.empty())
    {
        o.set("host_group", r.hostGroup);
    }

    if (r.notice)
    {
        o.set("notice", *r.notice);
    }

    if (r.fix && r.fix->packages)
    {
        o.set("fix", Json().set("packages", Packages::toJson(*r.fix->packages)));
    }
    else if (r.fix)
    {
        o.set("fix", Json().set("interpreter", r.fix->interpreter).set("script", r.fix->script));
    }

    return o;
}

std::optional<RuleFix> RuleParser::fixFromJson(const Json& o, std::string* why)
{
    if (o.isObject() && o.contains("packages"))
    {
        RuleFix f;

        if (o.size() != 1)
        {
            fail(why, "a fix is a script or a packages operation, not both");
            return std::nullopt;
        }

        std::string reason;
        if (!Packages::read(o["packages"], &f.packages.emplace(), &reason))
        {
            if (why)
            {
                *why = "the fix: " + reason;
            }

            return std::nullopt;
        }

        // its end date would pass while the rule stays
        if (f.packages->op == Packages::Op::HoldUpdates)
        {
            fail(why, "holding updates back cannot be a fix");
            return std::nullopt;
        }

        return f;
    }

    if (!o.isObject() || !o["interpreter"].isString() || !o["script"].isString())
    {
        fail(why, "a fix needs an interpreter and a script");
        return std::nullopt;
    }

    RuleFix f
    {
        o["interpreter"].asString(),
        o["script"].asString()
    };

    if (!ScriptLanguages::find(f.interpreter))
    {
        fail(why, "unknown script language in the fix");
        return std::nullopt;
    }

    if (f.script.empty() || f.script.size() > RuleFix::kMaxBody)
    {
        fail(why, "a fix script must be 1 byte to 16 KiB");
        return std::nullopt;
    }

    if (f.script.find('\0') != std::string::npos)
    {
        fail(why, "a fix script must be text");
        return std::nullopt;
    }

    return f;
}

Json RuleParser::withoutScripts(const Json& rules)
{
    Json list
    {
        Json::Array{}
    };

    for (Json r : rules["rules"].array())
    {
        if (r["fix"].contains("packages"))
        {
            r.set("fix", Json().set("packages", Json().set("op", r["fix"]["packages"]["op"].asString())));
        }
        else if (r.contains("fix"))
        {
            r.set("fix", Json().set("interpreter", r["fix"]["interpreter"].asString()));
        }

        list.push(std::move(r));
    }

    return Json().set("rules", std::move(list));
}

} // namespace updraft::fleet
