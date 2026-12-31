#include "Value.h"

#include "updraft/base/Json.h"
#include "updraft/github/ReleaseSource.h"

#include <algorithm>
#include <limits>

namespace updraft::agent
{

std::int64_t Value::bytes(const base::Json& v)
{
    const double number = v.asNumber(0);

    if (!(number > 0))
    {
        return 0;
    }

    if (number >= 9.2e18)
    {
        return std::numeric_limits<std::int64_t>::max();
    }

    return std::int64_t(number);
}

std::vector<std::string> Value::strings(const base::Json& v)
{
    std::vector<std::string> out;

    for (const base::Json& x : v.array())
    {
        out.push_back(x.asString());
    }

    return out;
}

bool Value::name(const std::string& s, std::size_t max, std::string_view allowed)
{
    if (s.empty() || s.size() > max)
    {
        return false;
    }

    const auto matches = [&](char ch)
    {
        const auto c = static_cast<unsigned char>(ch);

        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
               allowed.find(ch) != std::string_view::npos;
    };

    return std::ranges::all_of(s, matches);
}

} // namespace updraft::agent
