#include "updraft/os_packages/Dnf.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <cctype>

namespace updraft::os_packages
{

using base::Text;
using Argv = PackageManager::Argv;

Argv Dnf::waiting() const
{
    return { "dnf", "-C", "check-update" };
}

// "bash.x86_64  5.3.9-1.fc45  updates" for each, a long name on a line of its own. The exit code (100: there are some)
// has to fit.
WaitingUpdates Dnf::waitingFrom(const std::string& output, int exitCode) const
{
    int n = 0;

    for (const std::string& line : Text::split(output, '\n'))
    {
        if (Text::contains(line, "ache-only") || line.starts_with("Error") || line.starts_with("Ignoring repo"))
        {
            return { std::nullopt, "stale" };
        }

        if (line.starts_with("Obsoleting "))
        {
            break;
        }

        const std::vector<std::string> list = Text::words(line);
        const bool wrapped = line.starts_with(" ") || line.starts_with("\t");

        n += !wrapped && (list.size() == 3 || list.size() == 1) && Text::contains(list[0], ".");
    }

    if ((exitCode != 0 && exitCode != 100) || (exitCode == 100) != (n > 0))
    {
        return { std::nullopt, "output" };
    }

    return { n, {} };
}

Argv Dnf::heldList() const
{
    return { "dnf", "-q", "-C", "versionlock", "list" };
}

// dnf 4 given a name alone locks every version it can find, newer ones, too: so it gets the exact one.
Argv Dnf::hold(const fleet::PackageRef& installed) const
{
    return { "dnf", "-y", "versionlock", "add", installed.name + "-" + installed.version };
}

Argv Dnf::letGo(const std::string& name) const
{
    return { "dnf", "-y", "-C", "versionlock", "delete", name };
}

std::string Dnf::heldName(const std::string& line) const
{
    const std::string name = nameIn5(line);

    return name.empty() ? nameIn4(line) : name;
}

std::string Dnf::nameIn5(const std::string& line)
{
    static const std::string head = "Package name: ";

    return line.starts_with(head) ? line.substr(head.size()) : std::string();
}

// The name ends at the dash before the epoch: digits, then a colon. A line with "!" keeps a version away: no hold.
std::string Dnf::nameIn4(const std::string& line)
{
    const auto colon = line.find(':');
    const auto dash = colon == std::string::npos ? std::string::npos : line.rfind('-', colon);
    const bool found = dash != std::string::npos && dash + 1 < colon && !line.starts_with("!");

    const auto isDigit = [](unsigned char c)
    {
        return std::isdigit(c) != 0;
    };

    return found && std::all_of(line.begin() + std::ptrdiff_t(dash) + 1, line.begin() + std::ptrdiff_t(colon), isDigit)
               ? line.substr(0, dash)
               : std::string();
}

} // namespace updraft::os_packages
