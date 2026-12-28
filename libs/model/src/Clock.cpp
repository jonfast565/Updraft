#include "Clock.h"

#include "updraft/base/Json.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

namespace updraft
{

std::optional<int> Clock::parseHhMm(std::string_view s)
{
    if (s.size() != 5 || s[2] != ':')
    {
        return std::nullopt;
    }

    for (int i : { 0, 1, 3, 4 })
    {
        if (!std::isdigit(static_cast<unsigned char>(s[i])))
        {
            return std::nullopt;
        }
    }

    const int h = (s[0] - '0') * 10 + (s[1] - '0');
    const int m = (s[3] - '0') * 10 + (s[4] - '0');

    if (h > 23 || m > 59)
    {
        return std::nullopt;
    }

    return h * 60 + m;
}

int Clock::dayNumber(const std::string& name)
{
    static const std::array<const char*, 7> names = { "mon", "tue", "wed", "thu", "fri", "sat", "sun" };
    std::string part = name.substr(0, 3);

    for (char& c : part)
    {
        c = char(std::tolower(static_cast<unsigned char>(c)));
    }

    const auto matches = [&](const char* n)
    {
        return part == n;
    };

    const auto it = std::find_if(names.begin(), names.end(), matches);

    return it == names.end() ? 0 : int(it - names.begin()) + 1;
}

int Clock::intOr(const base::Json& v, int def)
{
    if (!v.isNumber())
    {
        return def;
    }

    const double number = v.asNumber();

    return number == std::floor(number) && std::fabs(number) < 2147483648.0 ? int(number) : def;
}

} // namespace updraft
