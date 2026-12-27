#include "Parser.h"

#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/fleet/Diagnostic.h"
#include "updraft/fleet/FieldDef.h"
#include "updraft/fleet/FieldType.h"
#include "updraft/fleet/PackageVersion.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/RuleParser.h"
#include "updraft/fleet/RuleSchema.h"
#include "updraft/fleet/Token.h"
#include "updraft/fleet/Unit.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace updraft::fleet
{

bool Parser::nameOk(std::string_view s, bool lowerOnly)
{
    if (s.empty() || s.size() > 40)
    {
        return false;
    }

    const auto matches = [&](char c)
    {
        return (c >= 'a' && c <= 'z') || (!lowerOnly && c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
               c == '_' || c == '-';
    };

    return std::all_of(s.begin(), s.end(), matches);
}

Parser::Parser(const std::u16string& text, const std::vector<Token>& tokens, std::vector<Diagnostic>* errors)
    : m_text(text),
      m_errors(errors)
{
    for (const Token& t : tokens)
    {
        if (t.kind != Token::Comment)
        {
            m_t.push_back(t);
        }
    }

    m_t.push_back({ Token::Error, int(text.size()), 0, {} }); // end marker: kind Error with length 0
}

std::vector<ComplianceRule> Parser::file()
{
    std::vector<ComplianceRule> rules;

    while (!atEnd())
    {
        if (int(rules.size()) >= RuleLanguage::kMaxRules)
        {
            report(peek(), "more than " + std::to_string(RuleLanguage::kMaxRules) + " rules");
            break;
        }

        if (auto r = rule())
        {
            rules.push_back(std::move(*r));
        }
        else
        {
            resync();
        }
    }

    return rules;
}

Parser::Node Parser::search()
{
    const Token first = peek();
    auto node = orExpr(0);

    if (!node)
    {
        return std::nullopt;
    }

    if (!atEnd())
    {
        report(peek(), "expected 'and', 'or' or the end, found " + describe(peek()));
        return std::nullopt;
    }

    std::string why;
    int leaves = 0;
    if (!RuleParser::validExpr(*node, 1, &leaves, &why))
    {
        report(first, why);
        return std::nullopt;
    }

    return node;
}

const Token& Parser::take()
{
    const Token& t = peek();

    if (!atEnd())
    {
        ++m_pos;
    }

    return t;
}

std::optional<ComplianceRule> Parser::rule()
{
    const Token head = take();
    if (!isWord(head, "rule"))
    {
        report(head, "expected 'rule', found " + describe(head));
        return std::nullopt;
    }

    const Token id = take();

    const bool idKind = id.kind == Token::Word || id.kind == Token::Number || id.kind == Token::Version;
    if (!idKind || !nameOk(id.text, true))
    {
        report(id, "a rule needs an id of 1-40 characters from a-z 0-9 . _ - ; found " + describe(id));
        return std::nullopt;
    }

    if (m_ids.count(id.text))
    {
        report(id, "there is already a rule '" + id.text + "'");
        return std::nullopt;
    }

    m_ids.insert(id.text);
    ComplianceRule r;
    r.id = id.text;
    r.title = id.text;

    if (peek().kind == Token::String)
    {
        const Token title = take();

        const size_t n = base::Text::utf16Length(title.text);
        if (n == 0 || n > 120)
        {
            report(title, "a title is 1-120 characters");
            return std::nullopt;
        }

        r.title = title.text;
    }

    if (atWord("for"))
    {
        take();

        if (!atWord("group"))
        {
            report(peek(), "expected 'group' after 'for', found " + describe(peek()));
            return std::nullopt;
        }

        take();
        const Token g = take();

        if (g.kind != Token::String || !nameOk(g.text, false))
        {
            report(g, "expected a group name in quotes (letters, digits . _ -), found " + describe(g));
            return std::nullopt;
        }

        r.hostGroup = g.text;
    }

    const Token colon = take();
    if (colon.kind != Token::Colon)
    {
        report(colon, "expected ':' before the condition, found " + describe(colon));
        return std::nullopt;
    }

    const auto node = orExpr(0);

    if (!node)
    {
        return std::nullopt;
    }

    if (!atEnd() && !atWord("rule"))
    {
        report(peek(), "expected 'and', 'or' or the next 'rule', found " + describe(peek()));
        return std::nullopt;
    }

    std::string why;
    int leaves = 0;
    if (!RuleParser::validExpr(*node, 1, &leaves, &why))
    {
        report(id, why);
        return std::nullopt;
    }

    if (node->contains("fact"))
    {
        static_cast<Condition&>(r) = *RuleParser::conditionFromJson(*node);
    }
    else
    {
        r.expr = *node;
    }

    return r;
}

Parser::Node Parser::group(const char* key, std::vector<base::Json> kids)
{
    if (kids.size() == 1)
    {
        return std::move(kids.front());
    }

    base::Json o;
    o.set(key, base::Json(base::Json::Array(std::move(kids))));
    return o;
}

Parser::Node Parser::orExpr(int depth)
{
    std::vector<base::Json> kids;

    do
    {
        auto k = andExpr(depth);

        if (!k)
        {
            return std::nullopt;
        }

        kids.push_back(std::move(*k));
    } while (atWord("or") && (take(), true));

    return group("any", std::move(kids));
}

Parser::Node Parser::andExpr(int depth)
{
    std::vector<base::Json> kids;

    do
    {
        auto k = unary(depth);

        if (!k)
        {
            return std::nullopt;
        }

        kids.push_back(std::move(*k));
    } while (atWord("and") && (take(), true));

    return group("all", std::move(kids));
}

Parser::Node Parser::unary(int depth)
{
    if (depth > ComplianceRule::kMaxDepth * 2)
    {
        report(peek(), "nested too deeply");
        return std::nullopt;
    }

    if (atWord("not"))
    {
        take();
        auto inner = unary(depth + 1);

        if (!inner)
        {
            return std::nullopt;
        }

        base::Json o;
        o.set("not", std::move(*inner));
        return o;
    }

    if (peek().kind == Token::LParen)
    {
        take();
        auto inner = orExpr(depth + 1);

        if (!inner)
        {
            return std::nullopt;
        }

        const Token close = take();
        if (close.kind != Token::RParen)
        {
            report(close, "expected ')', found " + describe(close));
            return std::nullopt;
        }

        return inner;
    }

    return condition();
}

Parser::Node Parser::condition()
{
    const Token path = take();

    if (path.kind != Token::Word || isKeyword(path.text))
    {
        report(path, "expected a field such as disk.free, found " + describe(path));
        return std::nullopt;
    }

    std::string why;
    const auto field = RuleSchema::resolve(path.text, &why);

    if (!field)
    {
        report(path, why);
        return std::nullopt;
    }

    const FieldType type = field->field->type;
    const Token op = take();
    Condition c;
    c.fact = field->factKey;

    if (isWord(op, "exists") || isWord(op, "missing"))
    {
        c.op = op.text == "exists" ? RuleOp::Present : RuleOp::Absent;
        return RuleParser::conditionToJson(c);
    }

    const bool opToken = op.kind == Token::Op || isWord(op, "contains") || isWord(op, "startswith");
    if (!opToken)
    {
        report(op, "expected an operator after " + path.text + ", found " + describe(op));
        return std::nullopt;
    }

    if (!RuleSchema::allows(type, op.text))
    {
        const std::string t = RuleSchema::typeName(type);
        report(op, "'" + op.text + "' does not apply to " + t + " fields; " + t + " allows " +
                       base::Text::join(RuleSchema::operatorsFor(type), ", ") + ", exists, missing");
        return std::nullopt;
    }

    auto value = valueFor(*field->field, op.text);

    if (!value)
    {
        return std::nullopt;
    }

    c.op = RuleSchema::ruleOp(type, op.text);
    c.value = std::move(*value);
    return RuleParser::conditionToJson(c);
}

std::optional<base::Json> Parser::valueFor(const FieldDef& f, const std::string& op)
{
    const Token v = take();
    switch (f.type)
    {
    case FieldType::Text:
        if (v.kind != Token::String)
        {
            report(v, "text is written in quotes, found " + describe(v));
            return std::nullopt;
        }

        if ((op == "contains" || op == "startswith") && v.text.empty())
        {
            report(v, "'" + op + "' needs some text to look for");
            return std::nullopt;
        }

        return base::Json(v.text);
    case FieldType::Package:
        if (v.kind != Token::String)
        {
            report(v, "a package version is written in quotes, found " + describe(v));
            return std::nullopt;
        }

        if (op != "contains" && op != "startswith" && !PackageVersion::validAnywhere(v.text))
        {
            report(v, "\"" + v.text + "\" is not a package version");
            return std::nullopt;
        }

        if (v.text.empty())
        {
            report(v, "'" + op + "' needs some text to look for");
            return std::nullopt;
        }

        return base::Json(v.text);
    case FieldType::Choice:
        if (v.kind == Token::String && std::find(f.choices.begin(), f.choices.end(), v.text) != f.choices.end())
        {
            return base::Json(v.text);
        }

        report(v, "expected \"" + base::Text::join(f.choices, "\" or \"") + "\", found " + describe(v));
        return std::nullopt;
    case FieldType::Bool:
        if (isWord(v, "true") || isWord(v, "false"))
        {
            return base::Json(v.text == "true");
        }

        report(v, "expected true or false, found " + describe(v));
        return std::nullopt;
    case FieldType::Version:
        if (v.kind != Token::Version || !base::Version::parse(v.text))
        {
            report(v, "expected a version like 1.2.0, found " + describe(v));
            return std::nullopt;
        }

        return base::Json(v.text);
    case FieldType::Number:
        if (v.kind != Token::Number)
        {
            report(v, "expected a number, found " + describe(v));
            return std::nullopt;
        }

        return number(v);
    case FieldType::Size:
    case FieldType::Duration:
        return quantity(f, v);
    }

    return std::nullopt;
}

std::optional<base::Json> Parser::quantity(const FieldDef& f, const Token& v)
{
    if (v.kind != Token::Number)
    {
        report(v, "expected a " + RuleSchema::typeName(f.type) + " such as " +
                      (f.type == FieldType::Size ? "10 GB" : "30 m") + ", found " + describe(v));
        return std::nullopt;
    }

    const Token unit = take();
    const Unit* u = unit.kind == Token::Word ? RuleSchema::findUnit(f.type, unit.text) : nullptr;

    if (!u)
    {
        std::vector<std::string> names;

        for (const Unit& k : f.type == FieldType::Size ? RuleSchema::sizeUnits() : RuleSchema::durationUnits())
        {
            names.push_back(k.name);
        }

        report(unit,
               "expected a unit (" + base::Text::join(names, ", ") + ") after " + v.text + ", found " + describe(unit));
        return std::nullopt;
    }

    const auto n = number(v);

    if (!n)
    {
        return std::nullopt;
    }

    return base::Json(n->asNumber() * u->factor / RuleSchema::findUnit(f.type, f.baseUnit)->factor);
}

std::optional<base::Json> Parser::number(const Token& t)
{
    double d = 0;
    std::from_chars(t.text.data(), t.text.data() + t.text.size(), d); // the lexer only makes \d+(\.\d+)?

    if (!std::isfinite(d) || d > 1e12)
    {
        report(t, "number too large");
        return std::nullopt;
    }

    return base::Json(d);
}

} // namespace updraft::fleet
