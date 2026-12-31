// +--------------------------------------------------------------------------------------------------+
// | File:        Lexer.h                                                                             |
// | Description: The class Lexer                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Text.h"
#include "updraft/rule_lang/Diagnostic.h"
#include "updraft/rule_lang/Token.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace updraft::fleet
{

class Lexer
{
public:
    static Diagnostic diagnosticAt(const std::u16string& text, int offset, int length, std::string message);

public:
    Lexer(const std::u16string& text, std::vector<Diagnostic>* errors)
        : m_text(text),
          m_errors(errors)
    {}

    std::vector<Token> run();

private:
    int size() const { return int(m_text.size()); }

    std::string slice(int start, int end) const
    {
        return base::Text::fromUtf16(std::u16string_view(m_text).substr(start, end - start));
    }

    void push(Token::Kind k, int start, int end, std::string text)
    {
        m_out.push_back({ k, start, end - start, std::move(text) });
    }

    void error(int start, int end, std::string msg)
    {
        push(Token::Error, start, end, slice(start, std::min(end, size())));

        if (m_errors)
        {
            m_errors->push_back(diagnosticAt(m_text, start, end - start, std::move(msg)));
        }
    }

    void comment();

    bool backslash(); // moves past the one in a text; false when nothing that may follow it does
    void string();

    void word();

    // 10 -> Number, 10GB -> Number + Word, 1.2.0 / 1.2.0-beta.1 -> Version
    void numberOrVersion();

    // Length of the leading \d+(\.\d+)? in `s` (0 if none). The run is ASCII.
    static int leadingNumber(std::string_view s);

    void punctuation(char16_t c);

    const std::u16string& m_text;
    std::vector<Diagnostic>* m_errors;
    int m_pos = 0;
    std::vector<Token> m_out;
};

} // namespace updraft::fleet
