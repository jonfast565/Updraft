#include "updraft/packager/Platforms.h"

#include "updraft/base/Platform.h"

#include <algorithm>
#include <map>

namespace updraft::packager
{

const std::vector<std::string>& Platforms::current()
{
    static const std::vector<std::string> ids =
    {
        "macos-arm64", "macos-x64", "windows-x64", "windows-arm64", "linux-x64", "linux-arm64", "haiku-x64"
    };

    return ids;
}

std::vector<std::string> Platforms::of(const std::vector<std::string>& systems)
{
    std::vector<std::string> ids;

    for (const std::string& id : current())
    {
        if (std::ranges::find(systems, os(id)) != systems.end())
        {
            ids.push_back(id);
        }
    }

    const std::string here = base::Platform::currentPlatformId();

    const auto matches = [&here](const std::string& id)
    {
        return id == here;
    };

    std::ranges::stable_partition(ids, matches);
    return ids;
}

std::string Platforms::os(const std::string& id)
{
    return id.substr(0, id.find('-'));
}

bool Platforms::old(const std::string& id)
{
    return os(id) == "windows9x" || os(id) == "windowsnt" || os(id) == "macosx" || os(id) == "macos9" ||
           os(id) == "riscos";
}

std::string Platforms::title(const std::string& id)
{
    static const std::map<std::string, std::string> titles =
    {
        {
            "macos-arm64",
            "macOS (Apple silicon)"
        },
        {
            "macos-x64",
            "macOS (Intel)"
        },
        {
            "windows-x64",
            "Windows (64-bit)"
        },
        {
            "windows-arm64",
            "Windows (ARM)"
        },
        {
            "windows-x86",
            "Windows (32-bit)"
        },
        {
            "linux-x64",
            "Linux (64-bit)"
        },
        {
            "linux-arm64",
            "Linux (ARM)"
        },
        {
            "haiku-x64",
            "Haiku (64-bit)"
        },
        {
            "windows9x-x86",
            "Windows 3.1 to Me"
        },
        {
            "windowsnt-x86",
            "Windows NT 3.1 to 8.1"
        },
        {
            "macosx-x86",
            "Mac OS X (Intel)"
        },
        {
            "macosx-ppc",
            "Mac OS X (PowerPC)"
        },
        {
            "macos9-ppc",
            "Mac OS 7.1 to 9 (PowerPC)"
        },
        {
            "macos9-m68k",
            "System 6 to Mac OS 8.1 (68K)"
        },
        {
            "riscos-arm",
            "RISC OS 5"
        }
    };

    const auto it = titles.find(id);

    return it == titles.end() ? id : it->second;
}

} // namespace updraft::packager
