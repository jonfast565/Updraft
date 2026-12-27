#include "updraft/fleet/RuleLanguage.h"

#include "Lexer.h"
#include "Parser.h"
#include "Printer.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Diagnostic.h"
#include "updraft/fleet/PackageVersion.h"
#include "updraft/fleet/RuleParser.h"
#include "updraft/fleet/Token.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace updraft::fleet
{

using base::Text;

std::vector<Token> RuleLanguage::tokenize(std::string_view text, std::vector<Diagnostic>* errors)
{
    const std::u16string u = Text::toUtf16(text);
    return Lexer(u, errors).run();
}

RuleLanguage::Result RuleLanguage::parse(std::string_view text)
{
    Result res;
    const std::u16string u = Text::toUtf16(text);

    if (int(u.size()) > kMaxChars)
    {
        res.errors.push_back(
            Lexer::diagnosticAt(u, kMaxChars, 1, "rules are limited to " + std::to_string(kMaxChars) + " characters"));
        return res;
    }

    const std::vector<Token> tokens = Lexer(u, &res.errors).run();
    Parser parser(u, tokens, &res.errors);
    std::vector<ComplianceRule> rules = parser.file();
    const auto byOffset = [](const Diagnostic& a, const Diagnostic& b)
    {
        return a.offset < b.offset;
    };

    std::stable_sort(res.errors.begin(), res.errors.end(), byOffset);

    if (res.errors.empty())
    {
        res.rules = std::move(rules);
    }

    return res;
}

std::string RuleLanguage::Search::problem() const
{
    if (errors.empty())
    {
        return {};
    }

    return "column " + std::to_string(errors.front().column) + ": " + errors.front().message;
}

RuleLanguage::Search RuleLanguage::parseCondition(std::string_view text)
{
    Search res;
    const std::u16string u = Text::toUtf16(text);

    if (u.size() > std::size_t(kMaxConditionChars))
    {
        res.errors.push_back(
            Lexer::diagnosticAt(u, kMaxConditionChars, 1,
                                "a condition is limited to " + std::to_string(kMaxConditionChars) + " characters"));
        return res;
    }

    const std::vector<Token> tokens = Lexer(u, &res.errors).run();
    auto node = Parser(u, tokens, &res.errors).search();
    const auto byOffset = [](const Diagnostic& a, const Diagnostic& b)
    {
        return a.offset < b.offset;
    };

    std::stable_sort(res.errors.begin(), res.errors.end(), byOffset);

    if (res.errors.empty() && node)
    {
        res.expr = std::move(*node);
    }

    return res;
}

std::optional<std::string> RuleLanguage::printRule(const ComplianceRule& r)
{
    const auto body = Printer::node(r.hasExpr() ? r.expr : RuleParser::conditionToJson(r), 0);

    if (!body)
    {
        return std::nullopt;
    }

    std::string head = "rule " + r.id;

    if (r.title != r.id)
    {
        head += " " + Printer::quoted(r.title);
    }

    if (!r.hostGroup.empty())
    {
        head += " for group " + Printer::quoted(r.hostGroup);
    }

    return head + ": " + *body;
}

std::string RuleLanguage::print(const std::vector<ComplianceRule>& rules, std::vector<std::string>* unwritable)
{
    std::vector<std::string> lines;

    for (const ComplianceRule& r : rules)
    {
        if (const auto s = printRule(r))
        {
            lines.push_back(*s);
        }
        else if (unwritable)
        {
            unwritable->push_back(r.id);
        }
    }

    return Text::join(lines, "\n") + (lines.empty() ? "" : "\n");
}

} // namespace updraft::fleet
