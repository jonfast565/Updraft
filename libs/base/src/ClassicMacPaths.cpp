#include "ClassicMacPaths.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::base
{

std::string ClassicMacPaths::folderOf(std::string_view path) const
{
    const std::size_t cut = path.rfind(':');

    return cut == std::string_view::npos ? std::string() : std::string(path.substr(0, cut));
}

bool ClassicMacPaths::absolute(std::string_view path) const
{
    const std::vector<std::string> parts = Text::split(path, ':');

    const auto wrong = [](const std::string& part)
    {
        return part.empty() || part == "..";
    };

    // "::" goes up, and a disk alone ends in one ':'.
    return parts.size() > 1 && parts.back() != ".." && std::none_of(parts.begin(), parts.end() - 1, wrong);
}

std::string ClassicMacPaths::problemOf(std::string_view name) const
{
    constexpr std::size_t kLongest = 31;

    if (name.empty() || name.find(':') != std::string_view::npos)
    {
        return "cannot be a file's name on Mac OS 9";
    }

    return name.size() > kLongest ? "is longer than the 31 characters Mac OS 9 allows" : "";
}

std::string ClassicMacPaths::fromScript(std::string_view path) const
{
    return Text::replaceAll(path.substr(path.rfind('/', 0) == 0 ? 1 : 0), "/", ":");
}

std::string ClassicMacPaths::toScript(std::string_view path) const
{
    return "/" + Text::replaceAll(path, ":", "/");
}

} // namespace updraft::base
