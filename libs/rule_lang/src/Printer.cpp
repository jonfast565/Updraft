#include "Printer.h"

#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/rule_lang/Condition.h"
#include "updraft/rule_lang/FieldDef.h"
#include "updraft/rule_lang/FieldType.h"
#include "updraft/rule_lang/RuleParser.h"
#include "updraft/rule_lang/RuleSchema.h"
#include "updraft/rule_lang/Unit.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace updraft::fleet
{

std::optional<std::string> Printer::shortIn(const std::vector<Unit>& units, double amount, bool wholeOnly)
{
    const double step = wholeOnly ? 1 : 1000;
    for (auto it = units.crbegin(); it != units.crend(); ++it)
    {
        const double count = amount / it->factor;
        if (count >= 1 && std::abs(count * step - std::round(count * step)) < 1e-6 * step)
        {
            return plain(count) + " " + it->name;
        }
    }

    return std::nullopt;
}

std::string Printer::quantity(double base, const FieldDef& f)
{
    const std::vector<Unit>& units = f.type == FieldType::Size ? RuleSchema::sizeUnits() : RuleSchema::durationUnits();
    const double baseFactor = RuleSchema::findUnit(f.type, f.baseUnit)->factor;
    for (const bool wholeOnly : { true, false }) // prefer "90 s" to "1.5 m"
    {
        if (const auto text = shortIn(units, base * baseFactor, wholeOnly))
        {
            return *text;
        }
    }

    return plain(base) + " " + f.baseUnit;
}

std::optional<std::string> Printer::value(FieldType t, const FieldDef& field, const base::Json& v)
{
    switch (t)
    {
    case FieldType::Package:
    case FieldType::Text:
        if (!v.isString())
        {
            return std::nullopt;
        }

        return quoted(v.asString());
    case FieldType::Choice:
        if (!v.isString() || std::find(field.choices.begin(), field.choices.end(), v.asString()) == field.choices.end())
        {
            return std::nullopt;
        }

        return quoted(v.asString());
    case FieldType::Bool:
        if (!v.isBool())
        {
            return std::nullopt;
        }

        return std::string(v.asBool() ? "true" : "false");
    case FieldType::Version:
        if (!v.isString() || !base::Version::parse(v.asString()))
        {
            return std::nullopt;
        }

        return v.asString();
    case FieldType::Number:
        if (!v.isNumber())
        {
            return std::nullopt;
        }

        return plain(v.asNumber());
    case FieldType::Size:
    case FieldType::Duration:
        if (!v.isNumber())
        {
            return std::nullopt;
        }

        return quantity(v.asNumber(), field);
    }

    return std::nullopt;
}

std::optional<std::string> Printer::condition(const Condition& c)
{
    const std::string path = RuleSchema::pathFor(c.fact);

    if (path.empty())
    {
        return std::nullopt;
    }

    const auto field = RuleSchema::resolve(path);

    if (!field)
    {
        return std::nullopt;
    }

    if (c.op == RuleOp::Present)
    {
        return path + " exists";
    }

    if (c.op == RuleOp::Absent)
    {
        return path + " missing";
    }

    const FieldType type = field->field->type;
    const std::string op = RuleSchema::opText(type, c.op);

    if (op.empty())
    {
        return std::nullopt;
    }

    const auto currentValue = value(type, *field->field, c.value);

    if (!currentValue)
    {
        return std::nullopt;
    }

    return path + " " + op + " " + *currentValue;
}

std::optional<std::string> Printer::node(const base::Json& n, int parentPrec)
{
    const auto joinKids = [&](const char* key, const char* word, int prec) -> std::optional<std::string>
    {
        std::vector<std::string> parts;

        for (const base::Json& k : n[key].array())
        {
            const auto currentNode = node(k, prec + 1);

            if (!currentNode)
            {
                return std::nullopt;
            }

            parts.push_back(*currentNode);
        }

        const std::string text = base::Text::join(parts, std::string(" ") + word + " ");

        return prec < parentPrec ? "(" + text + ")" : text;
    };

    if (n.contains("any"))
    {
        return joinKids("any", "or", 0);
    }

    if (n.contains("all"))
    {
        return joinKids("all", "and", 1);
    }

    if (n.contains("not"))
    {
        const auto inner = node(n["not"], 2);

        return inner ? std::optional<std::string>("not " + *inner) : std::nullopt;
    }

    const auto currentCondition = RuleParser::conditionFromJson(n);

    return currentCondition ? condition(*currentCondition) : std::nullopt;
}

} // namespace updraft::fleet
