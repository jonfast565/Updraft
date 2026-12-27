#include "updraft/uds/Lexer.h"

#include "updraft/uds/Token.h"

#include "updraft/base/Text.h"

namespace updraft::uds
{

using base::Text;

bool Lexer::isQuote(char16_t c)
{
    return c == u'"' || c == u'\'' || c == u'`';
}

bool Lexer::isSpace(char16_t c)
{
    return (c < 0xD800 || c > 0xDFFF) && Text::isUnicodeSpace(char32_t(c));
}

std::u16string_view Lexer::trimmed(std::u16string_view s)
{
    std::size_t b = 0;
    std::size_t size = s.size();

    while (b < size && isSpace(s[b]))
    {
        ++b;
    }

    while (size > b && isSpace(s[size - 1]))
    {
        --size;
    }

    return s.substr(b, size - b);
}

std::vector<Lexer::Token16> Lexer::tokenize16(std::u16string_view line, std::string* error)
{
    std::vector<Token16> out;

    std::size_t i = 0;
    const std::size_t n = line.size();
    while (i < n)
    {
        while (i < n && isSpace(line[i]))
        {
            ++i;
        }

        if (i >= n)
        {
            break;
        }

        Token16 token16;
        token16.col = int(i) + 1;
        token16.startsQuoted = isQuote(line[i]);

        bool prevEq = true; // a quote may open at word start or right after '='
        while (i < n && !isSpace(line[i]))
        {
            const char16_t c = line[i];

            if (isQuote(c) && prevEq)
            {
                const char16_t q = c;
                ++i;
                bool closed = false;

                while (i < n)
                {
                    if (line[i] == u'$' && i + 2 < n && line[i + 1] == u'\\')
                    {
                        token16.text += line.substr(i, 3); // keep $\x escape intact, even $\"
                        i += 3;
                        continue;
                    }

                    if (line[i] == q)
                    {
                        closed = true;
                        ++i;
                        break;
                    }

                    token16.text += line[i++];
                }

                if (!closed)
                {
                    if (error)
                    {
                        *error = "unterminated string starting at column " + std::to_string(token16.col);
                    }

                    return out;
                }

                prevEq = false;
                continue;
            }

            prevEq = c == u'=';
            token16.text += c;
            ++i;
        }

        out.push_back(std::move(token16));
    }

    return out;
}

std::u16string Lexer::stripComments16(std::u16string_view line, bool* inBlock)
{
    std::u16string out;

    std::size_t i = 0;
    const std::size_t n = line.size();
    char16_t quote = 0; // the open quote, or 0
    bool wordStart = true;
    while (i < n)
    {
        const char16_t c = line[i];

        if (*inBlock)
        {
            if (c == u'*' && i + 1 < n && line[i + 1] == u'/')
            {
                *inBlock = false;
                i += 2;
                out += u' ';
            }
            else
            {
                ++i;
            }

            continue;
        }

        if (quote)
        {
            if (c == u'$' && i + 2 < n && line[i + 1] == u'\\')
            {
                out += line.substr(i, 3);
                i += 3;
                continue;
            }

            if (c == quote)
            {
                quote = 0;
            }

            out += c;
            ++i;
            continue;
        }

        if (wordStart && (c == u';' || c == u'#'))
        {
            break;
        }

        if (wordStart && c == u'/' && i + 1 < n && line[i + 1] == u'*')
        {
            *inBlock = true;
            i += 2;
            continue;
        }

        if (isQuote(c) && (wordStart || (i > 0 && line[i - 1] == u'=')))
        {
            quote = c;
        }

        wordStart = isSpace(c);
        out += c;
        ++i;
    }

    return out;
}

bool Lexer::endsWithContinuation16(std::u16string_view line)
{
    const std::u16string_view text = trimmed(line);

    if (text.empty() || text.back() != u'\\')
    {
        return false;
    }

    char16_t quote = 0; // quote state up to the end

    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const char16_t c = text[i];
        if (quote)
        {
            if (c == u'$' && i + 2 < text.size() && text[i + 1] == u'\\')
            {
                i += 2;
                continue;
            }

            if (c == quote)
            {
                quote = 0;
            }
        }
        else if (isQuote(c) && (i == 0 || isSpace(text[i - 1]) || text[i - 1] == u'='))
        {
            quote = c;
        }
    }

    return !quote;
}

std::vector<Token> Lexer::tokenize(std::string_view line, std::string* error)
{
    std::vector<Token> out;

    for (Token16& t : tokenize16(Text::toUtf16(line), error))
    {
        out.push_back({ Text::fromUtf16(t.text), t.startsQuoted, t.col });
    }

    return out;
}

std::string Lexer::stripComments(std::string_view line, bool* inBlock)
{
    return Text::fromUtf16(stripComments16(Text::toUtf16(line), inBlock));
}

bool Lexer::endsWithContinuation(std::string_view line)
{
    return endsWithContinuation16(Text::toUtf16(line));
}

} // namespace updraft::uds
