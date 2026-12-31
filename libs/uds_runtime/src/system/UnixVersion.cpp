#include "UnixVersion.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <sys/utsname.h>

namespace updraft::uds
{

// VERSION_ID from an os-release file, unquoted; "" when absent.
std::string UnixVersion::osReleaseVersion(const std::string& file)
{
    const auto text = base::Fs::readFile(file, 64 * 1024);

    if (!text)
    {
        return {};
    }

    for (const std::string& line : base::Text::split(*text, '\n'))
    {
        if (!line.starts_with("VERSION_ID="))
        {
            continue;
        }

        std::string part = line.substr(11);

        if (part.size() >= 2 && (part.front() == '"' || part.front() == '\'') && part.back() == part.front())
        {
            part = part.substr(1, part.size() - 2);
        }

        return part;
    }

    return {};
}

std::string UnixVersion::osVersion() const
{
    utsname u{};

    return ::uname(&u) == 0 ? SystemProbe::firstVersion(u.release) : std::string();
}

std::string UnixVersion::productVersion() const
{
#ifdef __HAIKU__
    utsname u{};

    return ::uname(&u) == 0 ? std::string(u.release) : std::string(); // R1~beta6
#else
    std::string v = osReleaseVersion("/etc/os-release");

    if (v.empty())
    {
        v = osReleaseVersion("/usr/lib/os-release");
    }

    return v;
#endif
}

} // namespace updraft::uds
