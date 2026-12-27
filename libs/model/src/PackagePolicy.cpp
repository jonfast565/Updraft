#include "updraft/model/PackagePolicy.h"

namespace updraft
{

bool PackagePolicy::validVersion(std::string_view v)
{
    if (v.empty() || v.size() > 128)
    {
        return false;
    }

    const auto alnum = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    };

    if (!alnum(v.front()))
    {
        return false;
    }

    for (char c : v)
    {
        if (!alnum(c) && std::string_view("+._-:~").find(c) == std::string_view::npos)
        {
            return false;
        }
    }

    return true;
}

} // namespace updraft
