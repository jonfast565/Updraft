#include "Wildcard.h"

#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::base
{

std::optional<std::string> Wildcard::translate(std::string_view wc)
{
    std::string rx = "(?s:";

    for (std::size_t i = 0; i < wc.size();)
    {
        const char c = wc[i++];
        if (c == '*')
        {
            rx += "[^/]*";

            while (i < wc.size() && wc[i] == '*')
            {
                ++i;
            }
        }
        else if (c == '?')
        {
            rx += "[^/]";
        }
        else if (c == '[')
        {
            if (!charClass(wc, &i, &rx))
            {
                return std::nullopt;
            }
        }
        else
        {
            if (std::string_view("\\$()+.^{|}").find(c) != std::string_view::npos)
            {
                rx += '\\';
            }

            rx += c;
        }
    }

    return rx + ")";
}

bool Wildcard::charClass(std::string_view wc, std::size_t* i, std::string* rx)
{
    *rx += '[';

    if (*i >= wc.size())
    {
        return true;
    }

    if (wc[*i] == '!')
    {
        *rx += '^';
        ++*i;
    }

    if (*i < wc.size() && wc[*i] == ']')
    {
        *rx += wc[(*i)++];
    }

    while (*i < wc.size() && wc[*i] != ']')
    {
        if (wc[*i] == '/')
        {
            return false;
        }

        if (wc[*i] == '\\')
        {
            *rx += '\\';
        }

        *rx += wc[(*i)++];
    }

    return true;
}

} // namespace updraft::base
