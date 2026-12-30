#include "PosixPaths.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::base
{

std::string PosixPaths::folderOf(std::string_view path) const
{
    const std::size_t cut = path.rfind('/');

    return cut == std::string_view::npos ? std::string() : std::string(path.substr(0, std::max<std::size_t>(cut, 1)));
}

bool PosixPaths::absolute(std::string_view path) const
{
    const std::vector<std::string> parts = Text::split(path, '/');

    return path.size() > 1 && path.front() == '/' && std::find(parts.begin(), parts.end(), "..") == parts.end();
}

std::string PosixPaths::problemOf(std::string_view name) const
{
    constexpr std::size_t kLongest = 255;

    const bool bad = name.empty() || name == "." || name == ".." || name.find('/') != std::string_view::npos ||
                     name.find('\0') != std::string_view::npos;
    if (bad)
    {
        return "cannot be a file's name on this system";
    }

    return name.size() > kLongest ? "is too long for this system" : "";
}

std::string PosixPaths::fromScript(std::string_view path) const
{
    return std::string(path);
}

std::string PosixPaths::toScript(std::string_view path) const
{
    return std::string(path);
}

} // namespace updraft::base
