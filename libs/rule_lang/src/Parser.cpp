#include "Parser.h"

#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/rule_lang/Diagnostic.h"
#include "updraft/rule_lang/FieldDef.h"
#include "updraft/rule_lang/FieldType.h"
#include "updraft/rule_lang/PackageVersion.h"
#include "updraft/rule_lang/RuleLanguage.h"
#include "updraft/rule_lang/RuleParser.h"
#include "updraft/rule_lang/RuleSchema.h"
#include "updraft/rule_lang/Token.h"
#include "updraft/rule_lang/Unit.h"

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

        if (auto currentRule = rule())
        {
            rules.push_back(std::move(*currentRule));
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
    const Token& token = peek();

    if (!atEnd())
    {
        ++m_pos;
    }

    return token;
}

std::optional<Token> Parser::ruleId()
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
    return id;
}

bool Parser::ruleTitle(ComplianceRule* rule)
{
    if (peek().kind != Token::String)
    {
        return true;
    }

    const Token title = take();

    const size_t length = base::Text::utf16Length(title.text);
    if (length == 0 || length > 120)
    {
        report(title, "a title is 1-120 characters");
        return false;
    }

    rule->title = title.text;
    return true;
}

bool Parser::ruleGroup(ComplianceRule* rule)
{
    if (!atWord("for"))
    {
        return true;
    }

    take();

    if (!atWord("group"))
    {
        report(peek(), "expected 'group' after 'for', found " + describe(peek()));
        return false;
    }

    take();

    const Token group = take();

    if (group.kind != Token::String || !nameOk(group.text, false))
    {
        report(group, "expected a group name in quotes (letters, digits . _ -), found " + describe(group));
        return false;
    }

    rule->hostGroup = group.text;
    return true;
}

std::optional<ComplianceRule> Parser::rule()
{
    const auto id = ruleId();

    if (!id)
    {
        return std::nullopt;
    }

    ComplianceRule rule;
    rule.id = id->text;
    rule.title = id->text;

    if (!ruleTitle(&rule) || !ruleGroup(&rule))
    {
        return std::nullopt;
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
        report(*id, why);
        return std::nullopt;
    }

    if (node->contains("fact"))
    {
        static_cast<Condition&>(rule) = *RuleParser::conditionFromJson(*node);
    }
    else
    {
        rule.expr = *node;
    }

    return rule;
}

Parser::Node Parser::group(const char* key, std::vector<base::Json> kids)
{
    if (kids.size() == 1)
    {
        return std::move(kids.front());
    }

    base::Json json;

    json.set(key, base::Json(base::Json::Array(std::move(kids))));
    return json;
}

Parser::Node Parser::orExpr(int depth)
{
    std::vector<base::Json> kids;

    do
    {
        auto currentAndExpr = andExpr(depth);

        if (!currentAndExpr)
        {
            return std::nullopt;
        }

        kids.push_back(std::move(*currentAndExpr));
    } while (atWord("or") && (take(), true));

    return group("any", std::move(kids));
}

Parser::Node Parser::andExpr(int depth)
{
    std::vector<base::Json> kids;

    do
    {
        auto currentUnary = unary(depth);

        if (!currentUnary)
        {
            return std::nullopt;
        }

        kids.push_back(std::move(*currentUnary));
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

        base::Json json;

        json.set("not", std::move(*inner));
        return json;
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
    Condition condition;
    condition.fact = field->factKey;

    if (isWord(op, "exists") || isWord(op, "missing"))
    {
        condition.op = op.text == "exists" ? RuleOp::Present : RuleOp::Absent;
        return RuleParser::conditionToJson(condition);
    }

    const bool opToken = op.kind == Token::Op || isWord(op, "contains") || isWord(op, "startswith");
    if (!opToken)
    {
        report(op, "expected an operator after " + path.text + ", found " + describe(op));
        return std::nullopt;
    }

    if (!RuleSchema::allows(type, op.text))
    {
        const std::string typeName = RuleSchema::typeName(type);

        report(op, "'" + op.text + "' does not apply to " + typeName + " fields; " + typeName + " allows " +
                       base::Text::join(RuleSchema::operatorsFor(type), ", ") + ", exists, missing");
        return std::nullopt;
    }

    auto value = valueFor(*field->field, op.text);

    if (!value)
    {
        return std::nullopt;
    }

    condition.op = RuleSchema::ruleOp(type, op.text);
    condition.value = std::move(*value);
    return RuleParser::conditionToJson(condition);
}

std::optional<base::Json> Parser::valueFor(const FieldDef& f, const std::string& op)
{
    const Token token = take();
    switch (f.type)
    {
    case FieldType::Text:
        return textValue(token, op);
    case FieldType::Package:
        return packageValue(token, op);
    case FieldType::Choice:
        if (token.kind == Token::String && std::find(f.choices.begin(), f.choices.end(), token.text) != f.choices.end())
        {
            return base::Json(token.text);
        }

        report(token, "expected \"" + base::Text::join(f.choices, "\" or \"") + "\", found " + describe(token));
        return std::nullopt;
    case FieldType::Bool:
        if (isWord(token, "true") || isWord(token, "false"))
        {
            return base::Json(token.text == "true");
        }

        report(token, "expected true or false, found " + describe(token));
        return std::nullopt;
    case FieldType::Version:
        if (token.kind != Token::Version || !base::Version::parse(token.text))
        {
            report(token, "expected a version like 1.2.0, found " + describe(token));
            return std::nullopt;
        }

        return base::Json(token.text);
    case FieldType::Number:
        if (token.kind != Token::Number)
        {
            report(token, "expected a number, found " + describe(token));
            return std::nullopt;
        }

        return number(token);
    case FieldType::Size:
    case FieldType::Duration:
        return quantity(f, token);
    }

    return std::nullopt;
}

std::optional<base::Json> Parser::textValue(const Token& token, const std::string& op)
{
    if (token.kind != Token::String)
    {
        report(token, "text is written in quotes, found " + describe(token));
        return std::nullopt;
    }

    if ((op == "contains" || op == "startswith") && token.text.empty())
    {
        report(token, "'" + op + "' needs some text to look for");
        return std::nullopt;
    }

    return base::Json(token.text);
}

std::optional<base::Json> Parser::packageValue(const Token& token, const std::string& op)
{
    if (token.kind != Token::String)
    {
        report(token, "a package version is written in quotes, found " + describe(token));
        return std::nullopt;
    }

    if (op != "contains" && op != "startswith" && !PackageVersion::validAnywhere(token.text))
    {
        report(token, "\"" + token.text + "\" is not a package version");
        return std::nullopt;
    }

    if (token.text.empty())
    {
        report(token, "'" + op + "' needs some text to look for");
        return std::nullopt;
    }

    return base::Json(token.text);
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
    const Unit* otherUnit = unit.kind == Token::Word ? RuleSchema::findUnit(f.type, unit.text) : nullptr;

    if (!otherUnit)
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

    const auto currentNumber = number(v);

    if (!currentNumber)
    {
        return std::nullopt;
    }

    return base::Json(currentNumber->asNumber() * otherUnit->factor / RuleSchema::findUnit(f.type, f.baseUnit)->factor);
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
