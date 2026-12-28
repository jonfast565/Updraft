#include "Parser.h"

#include "Decimal.h"
#include "updraft/base/Json.h"

#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace updraft::base
{

std::optional<Json> Parser::run(std::string* err)
{
    skipSpace();

    auto currentValue = value(0);

    if (currentValue)
    {
        skipSpace();

        if (m_i != m_s.size())
        {
            currentValue = fail("unexpected trailing content");
        }
    }

    if (!currentValue && err)
    {
        *err = m_err + " at byte " + std::to_string(m_errAt);
    }

    return currentValue;
}

std::nullopt_t Parser::fail(const char* why)
{
    if (m_err.empty())
    {
        m_err = why;
        m_errAt = m_i;
    }

    return std::nullopt;
}

bool Parser::eat(char c)
{
    if (m_i < m_s.size() && m_s[m_i] == c)
    {
        ++m_i;
        return true;
    }

    return false;
}

bool Parser::literal(std::string_view word)
{
    if (m_s.substr(m_i, word.size()) != word)
    {
        return false;
    }

    m_i += word.size();
    return true;
}

std::optional<Json> Parser::value(int depth)
{
    if (m_i >= m_s.size())
    {
        return fail("unexpected end of input");
    }

    switch (m_s[m_i])
    {
    case '{':
        return object(depth);
    case '[':
        return array(depth);
    case '"':
    {
        auto text = string();

        if (!text)
        {
            return std::nullopt;
        }

        return Json(std::move(*text));
    }
    case 't':
        return literal("true") ? std::optional<Json>(Json(true)) : fail("invalid literal");
    case 'f':
        return literal("false") ? std::optional<Json>(Json(false)) : fail("invalid literal");
    case 'n':
        return literal("null") ? std::optional<Json>(Json()) : fail("invalid literal");
    default:
        return number();
    }
}

std::optional<Json> Parser::number()
{
    const std::size_t start = m_i;

    eat('-');

    if (eat('0'))
    {
        if (m_i < m_s.size() && std::isdigit(static_cast<unsigned char>(m_s[m_i])))
        {
            return fail("leading zero in number");
        }
    }
    else if (!digits())
    {
        m_i = start;
        return fail("unexpected character");
    }

    if (eat('.') && !digits())
    {
        return fail("digits expected after '.'");
    }

    if (m_i < m_s.size() && (m_s[m_i] == 'e' || m_s[m_i] == 'E'))
    {
        ++m_i;

        if (!eat('+'))
        {
            eat('-');
        }

        if (!digits())
        {
            return fail("digits expected in exponent");
        }
    }

    double d = 0;

    if (!Decimal::read(m_s.data() + start, m_s.data() + m_i, &d))
    {
        m_i = start;
        return fail("number out of range");
    }

    return Json(d);
}

bool Parser::digits()
{
    const std::size_t start = m_i;

    while (m_i < m_s.size() && std::isdigit(static_cast<unsigned char>(m_s[m_i])))
    {
        ++m_i;
    }

    return m_i > start;
}

bool Parser::hex4(unsigned* out)
{
    if (m_i + 4 > m_s.size())
    {
        return false;
    }

    unsigned v = 0;

    for (int k = 0; k < 4; ++k)
    {
        const char c = m_s[m_i + k];

        v <<= 4;

        if (c >= '0' && c <= '9')
        {
            v |= unsigned(c - '0');
        }
        else if (c >= 'a' && c <= 'f')
        {
            v |= unsigned(c - 'a' + 10);
        }
        else if (c >= 'A' && c <= 'F')
        {
            v |= unsigned(c - 'A' + 10);
        }
        else
        {
            return false;
        }
    }

    m_i += 4;

    *out = v;

    return true;
}

void Parser::appendUtf8(std::string& s, unsigned cp)
{
    if (cp < 0x80)
    {
        s += char(cp);
    }
    else if (cp < 0x800)
    {
        s += char(0xC0 | (cp >> 6));
        s += char(0x80 | (cp & 0x3F));
    }
    else if (cp < 0x10000)
    {
        s += char(0xE0 | (cp >> 12));
        s += char(0x80 | ((cp >> 6) & 0x3F));
        s += char(0x80 | (cp & 0x3F));
    }
    else
    {
        s += char(0xF0 | (cp >> 18));
        s += char(0x80 | ((cp >> 12) & 0x3F));
        s += char(0x80 | ((cp >> 6) & 0x3F));
        s += char(0x80 | (cp & 0x3F));
    }
}

bool Parser::copyUtf8(std::string& out)
{
    const unsigned char c = static_cast<unsigned char>(m_s[m_i]);
    int extra = 0;
    unsigned cp = 0;
    unsigned min = 0;

    if (c >= 0xC2 && c <= 0xDF)
    {
        extra = 1;
        cp = c & 0x1F;
        min = 0x80;
    }
    else if (c >= 0xE0 && c <= 0xEF)
    {
        extra = 2;
        cp = c & 0x0F;
        min = 0x800;
    }
    else if (c >= 0xF0 && c <= 0xF4)
    {
        extra = 3;
        cp = c & 0x07;
        min = 0x10000;
    }
    else
    {
        return false;
    }

    if (m_i + 1 + extra > m_s.size())
    {
        return false;
    }

    for (int k = 1; k <= extra; ++k)
    {
        const unsigned char cc = static_cast<unsigned char>(m_s[m_i + k]);

        if ((cc & 0xC0) != 0x80)
        {
            return false;
        }

        cp = (cp << 6) | (cc & 0x3F);
    }

    if (cp < min || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
    {
        return false;
    }

    out.append(m_s.substr(m_i, 1 + extra));
    m_i += 1 + extra;
    return true;
}

std::optional<std::string> Parser::string()
{
    ++m_i; // opening quote

    std::string out;
    while (m_i < m_s.size())
    {
        if (m_s[m_i] == '"')
        {
            ++m_i;
            return out;
        }

        if (!stringPart(out))
        {
            return std::nullopt;
        }
    }

    fail("unterminated string");
    return std::nullopt;
}

bool Parser::stringPart(std::string& out)
{
    const unsigned char c = static_cast<unsigned char>(m_s[m_i]);

    if (c < 0x20)
    {
        fail("control character in string");
        return false;
    }

    if (c == '\\')
    {
        return escape(out);
    }

    if (c < 0x80)
    {
        out += char(c);
        ++m_i;
        return true;
    }

    if (!copyUtf8(out))
    {
        fail("invalid UTF-8");
        return false;
    }

    return true;
}

bool Parser::escape(std::string& out)
{
    ++m_i;

    if (m_i >= m_s.size())
    {
        fail("unterminated escape");
        return false;
    }

    const char e = m_s[m_i++];
    switch (e)
    {
    case '"':
        out += '"';
        return true;
    case '\\':
        out += '\\';
        return true;
    case '/':
        out += '/';
        return true;
    case 'b':
        out += '\b';
        return true;
    case 'f':
        out += '\f';
        return true;
    case 'n':
        out += '\n';
        return true;
    case 'r':
        out += '\r';
        return true;
    case 't':
        out += '\t';
        return true;
    case 'u':
        return unicodeEscape(out);
    default:
        --m_i;
        fail("invalid escape");
        return false;
    }
}

bool Parser::unicodeEscape(std::string& out)
{
    unsigned cp = 0;

    if (!hex4(&cp))
    {
        fail("invalid \\u escape");
        return false;
    }

    if (cp >= 0xDC00 && cp <= 0xDFFF)
    {
        fail("lone low surrogate");
        return false;
    }

    if (cp >= 0xD800 && cp <= 0xDBFF)
    {
        unsigned lo = 0;

        if (!(eat('\\') && eat('u') && hex4(&lo)) || lo < 0xDC00 || lo > 0xDFFF)
        {
            fail("lone high surrogate");
            return false;
        }

        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
    }

    appendUtf8(out, cp);
    return true;
}

std::optional<Json> Parser::array(int depth)
{
    if (depth >= m_opt.maxDepth)
    {
        return fail("nesting too deep");
    }

    ++m_i;

    Json::Array items;

    skipSpace();

    if (eat(']'))
    {
        return Json(std::move(items));
    }

    for (;;)
    {
        skipSpace();

        auto currentValue = value(depth + 1);

        if (!currentValue)
        {
            return std::nullopt;
        }

        items.push_back(std::move(*currentValue));
        skipSpace();

        if (eat(']'))
        {
            return Json(std::move(items));
        }

        if (!eat(','))
        {
            return fail("expected ',' or ']'");
        }
    }
}

std::optional<Json> Parser::object(int depth)
{
    if (depth >= m_opt.maxDepth)
    {
        return fail("nesting too deep");
    }

    ++m_i;

    Json::Object members;

    skipSpace();

    if (eat('}'))
    {
        return Json(std::move(members));
    }

    for (;;)
    {
        skipSpace();

        if (m_i >= m_s.size() || m_s[m_i] != '"')
        {
            return fail("expected a string key");
        }

        auto key = string();

        if (!key)
        {
            return std::nullopt;
        }

        skipSpace();

        if (!eat(':'))
        {
            return fail("expected ':'");
        }

        skipSpace();

        auto currentValue = value(depth + 1);

        if (!currentValue)
        {
            return std::nullopt;
        }

        if (m_opt.refuseDuplicateKeys && members.contains(*key))
        {
            return fail("duplicate key");
        }

        members[*key] = std::move(*currentValue);
        skipSpace();

        if (eat('}'))
        {
            return Json(std::move(members));
        }

        if (!eat(','))
        {
            return fail("expected ',' or '}'");
        }
    }
}

} // namespace updraft::base
