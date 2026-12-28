#include "Decimal.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace updraft::base
{

bool Decimal::read(const char* from, const char* to, double* d)
{
#ifdef UPDRAFT_OLD_CHARCONV
    *d = std::strtod(std::string(from, to).c_str(), nullptr); // the parser has checked the form

    const auto matches = [](char c)
    {
        return c == 'e' || c == 'E';
    };

    const auto cmp = [](char c)
    {
        return c < '1' || c > '9';
    };

    const bool zero = std::all_of(from, std::find_if(from, to, matches), cmp);

    return std::isfinite(*d) && (*d != 0 || zero);
#else
    return std::from_chars(from, to, *d).ec == std::errc() && std::isfinite(*d);
#endif
}

char* Decimal::write(double d, char* from, char* to)
{
#ifdef UPDRAFT_OLD_CHARCONV
    int n = 0;

    for (int digits = 1; digits <= 17; ++digits)
    {
        n = std::snprintf(from, std::size_t(to - from), "%.*g", digits, d);

        if (std::strtod(from, nullptr) == d)
        {
            break;
        }
    }

    return from + n;
#else
    return std::to_chars(from, to, d).ptr;
#endif
}

} // namespace updraft::base
