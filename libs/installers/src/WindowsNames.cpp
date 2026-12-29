#include "WindowsNames.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <set>

namespace updraft::installers
{

using base::Text;

std::string WindowsNames::problem(const std::vector<PackedFile>& files)
{
    constexpr std::size_t kLongest = 200; // with the folder before it, Windows takes 259
    std::set<std::string> seen;
    for (const PackedFile& file : files)
    {
        if (file.in(PackedFile::Kind::Link))
        {
            return "it holds a link, which an installer for Windows can't carry: " + file.path;
        }

        for (const std::string& name : Text::split(file.path, '/'))
        {
            if (const std::string why = problemOf(name); !why.empty())
            {
                return why + ": " + file.path;
            }
        }

        if (Text::utf16Length(file.path) > kLongest)
        {
            return "a path is too long for Windows: " + file.path;
        }

        if (!seen.insert(Text::lower(file.path)).second)
        {
            return "Windows takes two names for the same: " + file.path;
        }
    }

    return {};
}

std::string WindowsNames::problemOf(const std::string& name)
{
    static const std::set<std::string> devices
    {
        "con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9", "lpt1",
        "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"
    };

    const auto isBad = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20 || std::string_view("<>:\"\\|?*").find(c) != std::string_view::npos;
    };

    if (name.empty() || std::ranges::any_of(name, isBad) || name.back() == '.' || name.back() == ' ')
    {
        return "Windows doesn't take this name";
    }

    return devices.contains(Text::lower(name.substr(0, name.find('.')))) ? "Windows keeps this name for itself" : "";
}

} // namespace updraft::installers
