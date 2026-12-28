#include "updraft/legacy/Attempt.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <set>
#include <utility>

namespace updraft::legacy
{

namespace
{

constexpr std::pair<Attempt::Result, std::string_view> kResults[] =
{
    {
        Attempt::Result::None,
        "none"
    },
    {
        Attempt::Result::Started,
        "started"
    },
    {
        Attempt::Result::Opened,
        "opened"
    },
    {
        Attempt::Result::Installed,
        "installed"
    },
    {
        Attempt::Result::Failed,
        "failed"
    },
    {
        Attempt::Result::Removed,
        "removed"
    },
};

}

std::string Attempt::name(Result r)
{
    auto matches = [r](const auto& e)
    {
        return e.first == r;
    };

    const auto it = std::find_if(std::begin(kResults), std::end(kResults), std::move(matches));

    return std::string(it->second);
}

std::optional<Attempt::Result> Attempt::fromName(std::string_view name)
{
    auto matches = [name](const auto& e)
    {
        return e.second == name;
    };

    const auto it = std::find_if(std::begin(kResults), std::end(kResults), std::move(matches));

    return it == std::end(kResults) ? std::nullopt : std::optional<Result>(it->first);
}

} // namespace updraft::legacy
