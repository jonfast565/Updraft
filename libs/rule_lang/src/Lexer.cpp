#include "Lexer.h"

#include "Chars.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/rule_lang/Diagnostic.h"
#include "updraft/rule_lang/Token.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace updraft::fleet
{

Diagnostic Lexer::diagnosticAt(const std::u16string& text, int offset, int length, std::string message)
{
    Diagnostic diagnostic;
    diagnostic.offset = offset;
    diagnostic.length = std::max(1, length);
    diagnostic.message = std::move(message);
    const int upto = std::min<int>(offset, int(text.size()));
    const auto begin = text.begin();
    const auto end = text.begin() + upto;
    diagnostic.line = int(std::count(begin, end, u'\n')) + 1;
    const auto lastNewline = std::find(std::make_reverse_iterator(end), std::make_reverse_iterator(begin), u'\n');
    diagnostic.column = upto - int(lastNewline.base() - begin) + 1;

    return diagnostic;
}

std::vector<Token> Lexer::run()
{
    while (m_pos < size())
    {
        const char16_t c = m_text[m_pos];

        if (Chars::space(c))
        {
            ++m_pos;
            continue;
        }

        if (c == u'#')
        {
            comment();
        }
        else if (c == u'"')
        {
            string();
        }
        else if (Chars::digit(c))
        {
            numberOrVersion();
        }
        else if (Chars::letter(c))
        {
            word();
        }
        else
        {
            punctuation(c);
        }
    }

    return m_out;
}

void Lexer::comment()
{
    const int start = m_pos;

    while (m_pos < size() && m_text[m_pos] != u'\n')
    {
        ++m_pos;
    }

    push(Token::Comment, start, m_pos, slice(start, m_pos));
}

bool Lexer::backslash()
{
    const bool good = m_pos + 1 < size() && (m_text[m_pos + 1] == u'"' || m_text[m_pos + 1] == u'\\');

    if (!good)
    {
        error(m_pos, m_pos + 2, "only \\\" and \\\\ can follow a backslash");
    }

    ++m_pos;
    return good;
}

void Lexer::string()
{
    const int start = m_pos++;
    std::u16string value;

    while (m_pos < size() && m_text[m_pos] != u'"' && m_text[m_pos] != u'\n')
    {
        if (m_text[m_pos] == u'\\' && !backslash())
        {
            continue;
        }

        value += m_text[m_pos++];
    }

    if (m_pos >= size() || m_text[m_pos] != u'"')
    {
        error(start, m_pos, "this text is missing its closing quote");
        return;
    }

    ++m_pos;

    if (value.size() > 200)
    {
        error(start, m_pos, "text longer than 200 characters");
        return;
    }

    push(Token::String, start, m_pos, base::Text::fromUtf16(value));
}

void Lexer::word()
{
    const int start = m_pos;

    while (m_pos < size() && Chars::word(m_text[m_pos]))
    {
        ++m_pos;
    }

    push(Token::Word, start, m_pos, slice(start, m_pos));
}

void Lexer::numberOrVersion()
{
    const int start = m_pos;

    while (m_pos < size() && Chars::word(m_text[m_pos]))
    {
        ++m_pos;
    }

    const std::string run = slice(start, m_pos);
    const int digits = leadingNumber(run);

    if (digits == int(run.size()))
    {
        push(Token::Number, start, m_pos, run);
        return;
    }

    const auto matches = [](char c)
    {
        return Chars::letter(char16_t(c));
    };

    const bool unitTail = digits > 0 && std::all_of(run.begin() + digits, run.end(), matches);
    if (unitTail)
    {
        push(Token::Number, start, start + digits, run.substr(0, digits));
        push(Token::Word, start + digits, m_pos, run.substr(digits));
        return;
    }

    push(Token::Version, start, m_pos, run);
}

int Lexer::leadingNumber(std::string_view s)
{
    size_t i = 0;

    while (i < s.size() && Chars::digit(char16_t(s[i])))
    {
        ++i;
    }

    if (i == 0)
    {
        return 0;
    }

    size_t j = i;
    if (j + 1 < s.size() && s[j] == '.' && Chars::digit(char16_t(s[j + 1])))
    {
        ++j;

        while (j < s.size() && Chars::digit(char16_t(s[j])))
        {
            ++j;
        }

        return int(j);
    }

    return int(i);
}

void Lexer::punctuation(char16_t c)
{
    const int start = m_pos++;

    const char16_t next = m_pos < size() ? m_text[m_pos] : u'\0';
    switch (c)
    {
    case u'(':
        push(Token::LParen, start, m_pos, "(");
        return;
    case u')':
        push(Token::RParen, start, m_pos, ")");
        return;
    case u':':
        push(Token::Colon, start, m_pos, ":");
        return;
    case u'<':
    case u'>':
        if (next == u'=')
        {
            ++m_pos;
        }

        push(Token::Op, start, m_pos, slice(start, m_pos));
        return;
    case u'=':
        if (next == u'=')
        {
            ++m_pos;
            push(Token::Op, start, m_pos, "==");
            return;
        }

        error(start, m_pos, "use == to compare");
        return;
    case u'!':
        if (next == u'=')
        {
            ++m_pos;
            push(Token::Op, start, m_pos, "!=");
            return;
        }

        error(start, m_pos, "use 'not' to negate, or != to compare");
        return;
    default:
        break;
    }

    if (Chars::highSurrogate(c) && m_pos < size())
    {
        ++m_pos; // one error for the whole character
    }

    error(start, m_pos, "unexpected character '" + slice(start, m_pos) + "'");
}

} // namespace updraft::fleet
