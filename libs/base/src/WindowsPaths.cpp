#include "WindowsPaths.h"

#include "updraft/base/Text.h"

#include <algorithm>

namespace updraft::base
{

std::string WindowsPaths::folderOf(std::string_view path) const
{
    const std::size_t cut = path.rfind('\\');

    if (cut == std::string_view::npos)
    {
        return {};
    }

    return std::string(path.substr(0, cut == 2 ? cut + 1 : cut));
}

bool WindowsPaths::absolute(std::string_view path) const
{
    const std::vector<std::string> parts = Text::split(path, '\\');
    if (path.size() < 3 || std::find(parts.begin(), parts.end(), "..") != parts.end())
    {
        return false;
    }

    return (path[1] == ':' && path[2] == '\\') || path.substr(0, 2) == "\\\\";
}

std::string WindowsPaths::problemOf(std::string_view name) const
{
    constexpr std::size_t kLongest = 200;

    const auto refused = [](char c)
    {
        const auto code = static_cast<unsigned char>(c);

        return code < 0x20 || code == 0x7f || std::string_view("/\\:*?\"<>|").find(c) != std::string_view::npos;
    };

    const bool bad = name.empty() || name.size() > kLongest || name.front() == ' ' || name.back() == ' ' ||
                     name.back() == '.' || std::any_of(name.begin(), name.end(), refused) || deviceName(name);

    return bad ? "cannot be a file's name on Windows" : "";
}

std::string WindowsPaths::fromScript(std::string_view path) const
{
    return Text::replaceAll(path, "/", "\\");
}

std::string WindowsPaths::toScript(std::string_view path) const
{
    return Text::replaceAll(path, "\\", "/");
}

bool WindowsPaths::deviceName(std::string_view name)
{
    static constexpr std::string_view kDevices[] = { "con", "prn", "aux", "nul", "clock$" };
    const std::string stem = Text::lower(name.substr(0, name.find('.')));

    if (std::find(std::begin(kDevices), std::end(kDevices), stem) != std::end(kDevices))
    {
        return true;
    }

    const bool port = stem.size() == 4 && (stem.compare(0, 3, "com") == 0 || stem.compare(0, 3, "lpt") == 0);

    return port && stem[3] >= '0' && stem[3] <= '9';
}

} // namespace updraft::base
