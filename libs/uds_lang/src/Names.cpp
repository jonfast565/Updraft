#include "Names.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"

#include <algorithm>
#include <cstdlib>

namespace updraft::uds
{

bool Names::upperIdent(const std::string& u)
{
    if (u.empty() || !(u[0] == '_' || (u[0] >= 'A' && u[0] <= 'Z')))
    {
        return false;
    }

    const auto matches = [](char c)
    {
        return c == '_' || (c >= 'A' && c <= 'Z') || T::asciiDigit(c);
    };

    return std::all_of(u.begin(), u.end(), matches);
}

bool Names::ascii(std::string_view s, bool firstDigit, std::string_view firstExtra, std::string_view restExtra)
{
    if (s.empty())
    {
        return false;
    }

    const auto ok = [](char c, bool digit, std::string_view extra)
    {
        return T::asciiLetter(c) || (digit && T::asciiDigit(c)) || extra.find(c) != std::string_view::npos;
    };

    if (!ok(s[0], firstDigit, firstExtra))
    {
        return false;
    }

    const auto matches = [&](char c)
    {
        return ok(c, true, restExtra);
    };

    return std::all_of(s.begin() + 1, s.end(), matches);
}

} // namespace updraft::uds
