#include "updraft/rule_lang/RuleParser.h"

#include "ComplianceRuleField.h"
#include "ComplianceRuleOpName.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/model/FleetAdvice.h"
#include "updraft/rule_lang/ComplianceRule.h"
#include "updraft/rule_lang/Condition.h"
#include "updraft/rule_lang/PackageVersion.h"
#include "updraft/rule_lang/RuleFix.h"
#include "updraft/rule_lang/RuleOp.h"
#include "updraft/script_text/ScriptLanguages.h"

#include <cmath>

namespace updraft::fleet
{

using base::Json;

namespace
{

const ComplianceRuleOpName kOps[] =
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

}

bool RuleParser::fail(std::string* why, const char* msg)
{
    if (why)
    {
        *why = msg;
    }

    return false;
}

bool RuleParser::validValue(const Json& v)
{
    if (v.isBool() || v.isNumber())
    {
        return true;
    }

    return v.isString() && base::Text::utf16Length(v.asString()) <= 200;
}

bool RuleParser::isVersionOp(RuleOp op)
{
    return op == RuleOp::VersionGe || op == RuleOp::VersionLt || op == RuleOp::VersionGt || op == RuleOp::VersionLe;
}

bool RuleParser::isPackageOp(RuleOp op)
{
    return op == RuleOp::PackageGe || op == RuleOp::PackageLt || op == RuleOp::PackageGt || op == RuleOp::PackageLe;
}

std::string RuleParser::opName(RuleOp op)
{
    for (const ComplianceRuleOpName& o : kOps)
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
    for (const ComplianceRuleOpName& o : kOps)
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
    const double number = v.asNumber();
    if (number == std::floor(number) && std::fabs(number) < 9.2e18)
    {
        return std::to_string(static_cast<long long>(number));
    }

    return v.dump();
}

std::optional<Condition> RuleParser::conditionFromJson(const Json& o, std::string* why)
{
    Condition condition;
    condition.fact = o["fact"].asString();
    const auto op = opFromName(o["op"].asString());

    if (!ComplianceRuleField::fact(condition.fact))
    {
        fail(why, "invalid fact key");
        return std::nullopt;
    }

    if (!op)
    {
        fail(why, "unknown operator");
        return std::nullopt;
    }

    condition.op = *op;

    if (condition.op == RuleOp::Present || condition.op == RuleOp::Absent)
    {
        return condition;
    }

    if (!validValue(o["value"]))
    {
        fail(why, "rule needs a string, number or bool value");
        return std::nullopt;
    }

    condition.value = o["value"];

    if (isVersionOp(condition.op) && !base::Version::parse(valueText(condition.value)))
    {
        fail(why, "version operators need a semantic version value");
        return std::nullopt;
    }

    if (isPackageOp(condition.op) &&
        !(condition.value.isString() && PackageVersion::validAnywhere(condition.value.asString())))
    {
        fail(why, "package operators need a package version in text");
        return std::nullopt;
    }

    const bool textOp = condition.op == RuleOp::Contains || condition.op == RuleOp::StartsWith;
    if (textOp && (!condition.value.isString() || condition.value.asString().empty()))
    {
        fail(why, "text operators need a non-empty text value");
        return std::nullopt;
    }

    return condition;
}

Json RuleParser::conditionToJson(const Condition& c)
{
    Json json;

    json.set("fact", c.fact).set("op", opName(c.op));

    if (c.op != RuleOp::Present && c.op != RuleOp::Absent)
    {
        json.set("value", c.value);
    }

    return json;
}

bool RuleParser::validParts(const Json& parts, int depth, int* leaves, std::string* why)
{
    if (!parts.isArray() || parts.size() < 2)
    {
        return fail(why, "all/any need at least two parts");
    }

    for (const Json& part : parts.array())
    {
        if (!part.isObject() || !validExpr(part, depth, leaves, why))
        {
            return false;
        }
    }

    return true;
}

bool RuleParser::validExpr(const Json& node, int depth, int* leaves, std::string* why)
{
    if (depth > ComplianceRule::kMaxDepth)
    {
        return fail(why, "rule is nested too deeply");
    }

    const bool all = node.contains("all");
    const bool any = node.contains("any");
    const bool no = node.contains("not");

    if (int(all) + int(any) + int(no) > 1 || ((all || any || no) && node.size() != 1))
    {
        return fail(why, "a rule node is exactly one of all, any, not or a condition");
    }

    if (all || any)
    {
        return validParts(node[all ? "all" : "any"], depth + 1, leaves, why);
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
    ComplianceRule rule;
    rule.id = o["id"].asString();
    rule.title = o["title"].asString();
    rule.hostGroup = o["host_group"].asString();
    const std::size_t titleLength = base::Text::utf16Length(rule.title);

    if (!ComplianceRuleField::name(rule.id, 40, true))
    {
        fail(why, "rule id must be 1-40 of a-z 0-9 . _ -");
        return std::nullopt;
    }

    if (titleLength == 0 || titleLength > 120)
    {
        fail(why, "rule title must be 1-120 characters");
        return std::nullopt;
    }

    if (!rule.hostGroup.empty() && !ComplianceRuleField::name(rule.hostGroup, 40, false))
    {
        fail(why, "invalid host group");
        return std::nullopt;
    }

    if (o.contains("fix"))
    {
        rule.fix = fixFromJson(o["fix"], why);

        if (!rule.fix)
        {
            return std::nullopt;
        }
    }

    if (o.contains("notice"))
    {
        rule.notice = o["notice"].asString();

        if (!o["notice"].isString() || !FleetAdvice::validText(*rule.notice))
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

        rule.expr = o["expr"];
        return rule;
    }

    const auto condition = conditionFromJson(o, why);

    if (!condition)
    {
        return std::nullopt;
    }

    static_cast<Condition&>(rule) = *condition;
    return rule;
}

Json RuleParser::toJson(const ComplianceRule& r)
{
    Json json;

    if (r.hasExpr())
    {
        json.set("expr", r.expr);
    }
    else
    {
        json = conditionToJson(r);
    }

    json.set("id", r.id).set("title", r.title);

    if (!r.hostGroup.empty())
    {
        json.set("host_group", r.hostGroup);
    }

    if (r.notice)
    {
        json.set("notice", *r.notice);
    }

    if (r.fix && r.fix->packages)
    {
        json.set("fix", Json().set("packages", Packages::toJson(*r.fix->packages)));
    }
    else if (r.fix)
    {
        json.set("fix", Json().set("interpreter", r.fix->interpreter).set("script", r.fix->script));
    }

    return json;
}

std::optional<RuleFix> RuleParser::packagesFix(const Json& o, std::string* why)
{
    RuleFix fix;

    if (o.size() != 1)
    {
        fail(why, "a fix is a script or a packages operation, not both");
        return std::nullopt;
    }

    std::string reason;
    if (!Packages::read(o["packages"], &fix.packages.emplace(), &reason))
    {
        if (why)
        {
            *why = "the fix: " + reason;
        }

        return std::nullopt;
    }

    // its end date would pass while the rule stays
    if (fix.packages->op == Packages::Op::HoldUpdates)
    {
        fail(why, "holding updates back cannot be a fix");
        return std::nullopt;
    }

    return fix;
}

std::optional<RuleFix> RuleParser::fixFromJson(const Json& o, std::string* why)
{
    if (o.isObject() && o.contains("packages"))
    {
        return packagesFix(o, why);
    }

    if (!o.isObject() || !o["interpreter"].isString() || !o["script"].isString())
    {
        fail(why, "a fix needs an interpreter and a script");
        return std::nullopt;
    }

    RuleFix fix
    {
        o["interpreter"].asString(),
        o["script"].asString()
    };

    if (!ScriptLanguages::find(fix.interpreter))
    {
        fail(why, "unknown script language in the fix");
        return std::nullopt;
    }

    if (fix.script.empty() || fix.script.size() > RuleFix::kMaxBody)
    {
        fail(why, "a fix script must be 1 byte to 16 KiB");
        return std::nullopt;
    }

    if (fix.script.find('\0') != std::string::npos)
    {
        fail(why, "a fix script must be text");
        return std::nullopt;
    }

    return fix;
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
