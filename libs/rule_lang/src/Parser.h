// +--------------------------------------------------------------------------------------------------+
// | File:        Parser.h                                                                            |
// | Description: The class Parser                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Lexer.h"
#include "updraft/rule_lang/ComplianceRule.h"
#include "updraft/rule_lang/Diagnostic.h"
#include "updraft/rule_lang/FieldDef.h"
#include "updraft/rule_lang/RuleSchema.h"
#include "updraft/rule_lang/Token.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

namespace updraft::fleet
{

class Parser
{
    // Whole-string name rules for ids and groups.
    static bool nameOk(std::string_view s, bool lowerOnly);

public:
    Parser(const std::u16string& text, const std::vector<Token>& tokens, std::vector<Diagnostic>* errors);

    std::vector<ComplianceRule> file();

    using Node = std::optional<base::Json>;

    Node search();

private:
    bool atEnd() const { return m_pos >= int(m_t.size()) - 1; }

    const Token& peek() const { return m_t[std::min<size_t>(m_pos, m_t.size() - 1)]; }

    static bool isWord(const Token& t, const char* w) { return t.kind == Token::Word && t.text == w; }

    bool atWord(const char* w) const { return isWord(peek(), w); }

    const Token& take();

    // An Error token has been reported by the lexer already.
    void report(const Token& t, std::string msg)
    {
        if (t.kind == Token::Error && t.length > 0)
        {
            return;
        }

        m_errors->push_back(Lexer::diagnosticAt(m_text, t.offset, t.length ? t.length : 1, std::move(msg)));
    }

    static std::string describe(const Token& t)
    {
        return t.length == 0 ? "the end" : "'" + (t.kind == Token::String ? "\"" + t.text + "\"" : t.text) + "'";
    }

    void resync()
    {
        while (!atEnd() && !atWord("rule"))
        {
            ++m_pos;
        }
    }

    // The parts of a rule in their order. The last two may be left out; false: there is one, and it is wrong.
    std::optional<Token> ruleId();
    bool ruleTitle(ComplianceRule* rule);
    bool ruleGroup(ComplianceRule* rule);
    std::optional<ComplianceRule> rule();

    static Node group(const char* key, std::vector<base::Json> kids);

    Node orExpr(int depth);

    Node andExpr(int depth);

    Node unary(int depth);

    static bool isKeyword(const std::string& w)
    {
        const auto keywords = RuleSchema::keywords();

        return std::find(keywords.begin(), keywords.end(), w) != keywords.end();
    }

    Node condition();

    std::optional<base::Json> valueFor(const FieldDef& f, const std::string& op);

    std::optional<base::Json> textValue(const Token& token, const std::string& op);

    std::optional<base::Json> packageValue(const Token& token, const std::string& op);

    std::optional<base::Json> quantity(const FieldDef& f, const Token& v);

    std::optional<base::Json> number(const Token& t);

    const std::u16string& m_text;
    std::vector<Diagnostic>* m_errors;
    std::vector<Token> m_t;
    size_t m_pos = 0;
    std::set<std::string> m_ids;
};

} // namespace updraft::fleet
