#include "Chars.h"

#include <cctype>
#include <string>
#include <string_view>

namespace updraft::base
{

bool Chars::valid(std::string_view s, std::string_view extra)
{
    for (std::size_t i = 0; i < s.size(); ++i)
    {
        const char c = s[i];

        if (c == '%')
        {
            if (i + 2 >= s.size())
            {
                return false;
            }

            if (!hex(s[i + 1]) || !hex(s[i + 2]))
            {
                return false;
            }

            i += 2;
            continue;
        }

        if (!unreserved(c) && !subDelim(c) && extra.find(c) == std::string_view::npos)
        {
            return false;
        }
    }

    return true;
}

std::string Chars::lower(std::string_view s)
{
    std::string text(s);

    for (char& c : text)
    {
        c = char(std::tolower(static_cast<unsigned char>(c)));
    }

    return text;
}

} // namespace updraft::base
