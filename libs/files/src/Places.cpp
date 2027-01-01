#include "updraft/files/Places.h"

#include "Place.h"

#include <array>

namespace updraft::files
{

namespace
{

// No links: "/tmp" is one on a Mac, and none is followed.
constexpr std::array<Place, 6> kPlaces
{
    {
        { "programs", "/Applications", "/opt", "C:/Program Files", "/boot/system/apps" },
        { "people", "/Users", "/home", "C:/Users", "/boot/home" },
        { "shared", "/Users/Shared", "/srv", "C:/Users/Public", "" },
        { "settings", "/Library/Application Support", "/etc", "C:/ProgramData", "/boot/system/settings" },
        { "logs", "/Library/Logs", "/var/log", "C:/Windows/Logs", "/boot/system/var/log" },
        { "temp", "/private/tmp", "/tmp", "C:/Windows/Temp", "/boot/system/cache/tmp" }
    }
};

}

const std::vector<std::string>& Places::all()
{
    static const std::vector<std::string> names = []
    {
        std::vector<std::string> out;

        for (const Place& p : kPlaces)
        {
            out.emplace_back(p.name);
        }

        return out;
    }();

    return names;
}

std::string Places::path(const std::string& place, const std::string& system)
{
    for (const Place& p : kPlaces)
    {
        if (place == p.name)
        {
            return system == "macos"     ? p.mac
                   : system == "linux"   ? p.linux
                   : system == "windows" ? p.windows
                   : system == "haiku"   ? p.haiku
                                         : "";
        }
    }

    return {};
}

std::optional<std::string> Places::filled(const std::string& path, const std::string& system)
{
    const auto here = [&system](const std::string& place)
    {
        return Places::path(place, system);
    };

    return filled(path, Find(here));
}

std::optional<std::string> Places::filled(const std::string& path, const Find& find)
{
    if (path.empty() || path[0] != '{')
    {
        return path;
    }

    const std::size_t end = path.find('}');

    if (end == std::string::npos || (end + 1 < path.size() && path[end + 1] != '/'))
    {
        return std::nullopt;
    }

    const std::string folder = find(path.substr(1, end - 1));

    return folder.empty() ? std::nullopt : std::optional<std::string>(folder + path.substr(end + 1));
}

} // namespace updraft::files
