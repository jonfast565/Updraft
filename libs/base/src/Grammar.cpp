#include "Grammar.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <string_view>
#include <vector>

namespace updraft::base
{

bool Grammar::number(std::string_view s, int* out)
{
    if (!isDigits(s) || (s.size() > 1 && s[0] == '0'))
    {
        return false;
    }

    const auto result = std::from_chars(s.data(), s.data() + s.size(), *out);

    return result.ec == std::errc() && result.ptr == s.data() + s.size();
}

std::vector<std::string_view> Grammar::split(std::string_view s, char sep)
{
    std::vector<std::string_view> out;
    for (std::size_t at = 0;;)
    {
        const std::size_t next = s.find(sep, at);

        out.push_back(s.substr(at, next == std::string_view::npos ? next : next - at));

        if (next == std::string_view::npos)
        {
            return out;
        }

        at = next + 1;
    }
}

bool Grammar::identifier(std::string_view s, bool preRelease)
{
    const auto matches = [](unsigned char c)
    {
        return isIdentChar(c);
    };

    if (s.empty() || !std::all_of(s.begin(), s.end(), matches))
    {
        return false;
    }

    return !(preRelease && isDigits(s) && s.size() > 1 && s[0] == '0');
}

std::string_view Grammar::trim(std::string_view s)
{
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())))
    {
        s.remove_prefix(1);
    }

    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())))
    {
        s.remove_suffix(1);
    }

    return s;
}

} // namespace updraft::base
