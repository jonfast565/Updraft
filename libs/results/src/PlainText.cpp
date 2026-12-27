#include "updraft/results/PlainText.h"

#include <cstddef>

namespace updraft::results
{

// Past an escape sequence that starts at `i` (an ESC, or the one-character form of CSI, OSC ... that `c1` names).
std::size_t PlainText::pastEscape(std::string_view s, std::size_t i, char kind)
{
    const auto at = [&](std::size_t k)
    {
        return k < s.size() ? static_cast<unsigned char>(s[k]) : 0;
    };

    if (kind == '[')
    {
        // CSI: parameters, then a final byte from @ to ~
        while (i < s.size() && at(i) >= 0x20 && at(i) < 0x40)
        {
            ++i;
        }

        return at(i) >= 0x40 && at(i) < 0x7F ? i + 1 : i;
    }

    if (kind == ']' || kind == 'P' || kind == 'X' || kind == '^' || kind == '_')
    {
        // a string, to BEL, ESC \ or the end of the line
        while (i < s.size() && s[i] != '\n')
        {
            if (s[i] == '\a')
            {
                return i + 1;
            }

            if (s[i] == '\x1B')
            {
                return at(i + 1) == '\\' ? i + 2 : i;
            }

            if (at(i) == 0xC2 && at(i + 1) == 0x9C)
            {
                return i + 2;
            }

            ++i;
        }

        return i;
    }

    if (std::string_view(" #%()*+-./").find(kind) != std::string_view::npos)
    {
        return at(i) >= 0x30 && at(i) < 0x7F ? i + 1 : i; // a character set
    }

    return i;
}

std::string PlainText::clean(std::string_view s)
{
    std::string out;
    out.reserve(s.size());

    for (std::size_t i = 0; i < s.size();)
    {
        const auto c = static_cast<unsigned char>(s[i]);
        const unsigned char n = i + 1 < s.size() ? static_cast<unsigned char>(s[i + 1]) : 0;

        if (c == 0x1B)
        {
            i = n ? pastEscape(s, i + 2, char(n)) : i + 1;
            continue;
        }

        if (c == 0xC2 && n >= 0x80 && n < 0xA0)
        {
            i = pastEscape(s, i + 2, char(n - 0x40));
            continue;
        } // C1 controls

        if (c == '\r')
        {
            out += '\n';
            i += n == '\n' ? 2 : 1;
            continue;
        }

        // marks that reorder text on screen
        if (c == 0xE2 && i + 2 < s.size() &&
            ((n == 0x80 && static_cast<unsigned char>(s[i + 2]) >= 0xAA &&
              static_cast<unsigned char>(s[i + 2]) <= 0xAE) ||
             (n == 0x81 && static_cast<unsigned char>(s[i + 2]) >= 0xA6 &&
              static_cast<unsigned char>(s[i + 2]) <= 0xA9)))
        {
            i += 3;
            continue;
        }

        if ((c >= 0x20 && c != 0x7F) || c == '\n' || c == '\t')
        {
            out += s[i];
        }

        ++i;
    }

    return out;
}

} // namespace updraft::results
