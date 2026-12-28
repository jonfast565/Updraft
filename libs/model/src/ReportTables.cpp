#include "ReportTables.h"

#include "Kind.h"

#include <algorithm>

namespace updraft
{

const Kind* ReportTables::listOf(std::string_view id)
{
    auto matches = [id](const Kind& k)
    {
        return id.starts_with(k.prefix);
    };

    const auto it = std::find_if(kLists.begin(), kLists.end(), std::move(matches));

    return it == kLists.end() ? nullptr : &*it;
}

const Kind* ReportTables::readyOf(std::string_view id)
{
    auto matches = [id](const Kind& k)
    {
        return id == k.prefix;
    };

    const auto it = std::find_if(kReady.begin(), kReady.end(), std::move(matches));

    return it == kReady.end() ? nullptr : &*it;
}

} // namespace updraft
