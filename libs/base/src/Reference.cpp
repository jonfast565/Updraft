#include "Reference.h"

#include "Chars.h"

#include <cctype>

namespace updraft::base
{

bool Reference::hasScheme(std::string_view r)
{
    const std::size_t colon = r.find(':');

    if (colon == 0 || colon == std::string_view::npos || colon > r.find_first_of("/?#"))
    {
        return false;
    }

    if (!Chars::alpha(r[0]))
    {
        return false;
    }

    for (char c : r.substr(0, colon))
    {
        if (!Chars::alpha(c) && !Chars::digit(c) && c != '+' && c != '-' && c != '.')
        {
            return false;
        }
    }

    return true;
}

Reference Reference::split(std::string_view r)
{
    Reference ref;

    if (const auto hash = r.find('#'); hash != std::string_view::npos)
    {
        ref.hasFragment = true;
        ref.fragment = r.substr(hash + 1);
        r = r.substr(0, hash);
    }

    if (const auto found = r.find('?'); found != std::string_view::npos)
    {
        ref.hasQuery = true;
        ref.query = r.substr(found + 1);
        r = r.substr(0, found);
    }

    ref.path = r;
    return ref;
}

} // namespace updraft::base
