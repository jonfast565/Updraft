#include "Str.h"

namespace updraft::uds
{

Str::U16 Str::lower(U16View s)
{
    U16 o(s);

    for (char16_t& c : o)
    {
        if (c >= u'A' && c <= u'Z')
        {
            c = char16_t(c - u'A' + u'a');
        }
    }

    return o;
}

Str::U16 Str::firstWord(U16View s)
{
    std::size_t i = 0;

    while (i < s.size() && !(s[i] == u' ' || (s[i] >= u'\t' && s[i] <= u'\r')))
    {
        ++i;
    }

    return U16(s.substr(0, i));
}

Str::U16 Str::replaceAll(U16 s, U16View from, U16View to)
{
    if (from.empty())
    {
        return s;
    }

    for (std::size_t at = s.find(from); at != U16::npos; at = s.find(from, at + to.size()))
    {
        s.replace(at, from.size(), to);
    }

    return s;
}

std::vector<Str::U16> Str::lines(U16View s)
{
    std::vector<U16> out;
    std::size_t start = 0;

    for (std::size_t nl = s.find(u'\n'); nl != U16::npos; nl = s.find(u'\n', start))
    {
        out.emplace_back(s.substr(start, nl - start));
        start = nl + 1;
    }

    out.emplace_back(s.substr(start));
    return out;
}

} // namespace updraft::uds
