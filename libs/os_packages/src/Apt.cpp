#include "updraft/os_packages/Apt.h"

#include "updraft/base/Text.h"
#include "updraft/rule_lang/Packages.h"

namespace updraft::os_packages
{

using base::Text;
using Argv = PackageManager::Argv;

base::Environment Apt::environment() const
{
    base::Environment env = PackageManager::environment();

    env.insert("DEBIAN_FRONTEND", "noninteractive");
    return env;
}

// It waits for another run's lock. keepConfig: nobody is there to answer, so the owner's edited configuration files
// stay.
Argv Apt::command(bool keepConfig, const Argv& rest)
{
    Argv argv = { "apt-get", "-y", "-q", "-o", "DPkg::Lock::Timeout=300" };

    if (keepConfig)
    {
        argv.insert(argv.end(), { "-o", "Dpkg::Options::=--force-confdef", "-o", "Dpkg::Options::=--force-confold" });
    }

    argv.insert(argv.end(), rest.begin(), rest.end());
    return argv;
}

Argv Apt::install(const Refs& refs, bool downgrade) const
{
    return with(command(true, downgrade ? Argv{ "--allow-downgrades", "install" } : Argv{ "install" }), refs);
}

Argv Apt::remove(const Refs& refs) const
{
    return withNames(command(false, { "remove" }), refs);
}

Argv Apt::refresh() const
{
    return { "apt-get", "-q", "-o", "DPkg::Lock::Timeout=300", "update" };
}

Argv Apt::upgrade(const Refs& refs) const
{
    return with(
        command(true, refs.empty() ? Argv{ "--with-new-pkgs", "upgrade" } : Argv{ "--only-upgrade", "install" }), refs);
}

Argv Apt::waiting() const
{
    return { "apt-get", "-s", "-o", "Debug::NoLocking=1", "dist-upgrade" };
}

// "3 upgraded, 1 newly installed, 0 to remove and 2 not upgraded." and an "Inst" line for each of the first two. The
// lines have to fit the counts.
WaitingUpdates Apt::waitingFrom(const std::string& output, int exitCode) const
{
    std::optional<std::int64_t> upgraded;
    std::optional<std::int64_t> added;
    std::optional<std::int64_t> held;
    std::int64_t steps = 0;

    for (const std::string& each : Text::split(output, '\n'))
    {
        const std::string line = Text::trimmed(each);

        steps += line.starts_with("Inst ");

        if (!Text::contains(line, " upgraded, ") || !Text::contains(line, " newly installed, "))
        {
            continue;
        }

        upgraded = Text::numberBetween(line, "", " upgraded, ");
        added = Text::numberBetween(line, " upgraded, ", " newly installed, ");
        held = Text::numberBetween(line, " to remove and ", " not upgraded.");
    }

    if (exitCode != 0 || !upgraded || !added || !held || steps < *upgraded || steps - *upgraded != *added)
    {
        return { std::nullopt, "output" };
    }

    return { int(*upgraded + *held), {} };
}

Argv Apt::query(const std::string& name) const
{
    return { "dpkg-query", "-W", "-f=${Status}|${Version}", name };
}

std::optional<std::string> Apt::versionFrom(const std::string& output, int exitCode, const std::string&) const
{
    if (exitCode != 0)
    {
        return std::string(); // not installed
    }

    const std::string out = Text::trimmed(output);
    const std::size_t bar = out.find('|');

    if (bar == std::string::npos)
    {
        return std::nullopt;
    }

    return out.substr(0, bar).ends_with(" installed") ? out.substr(bar + 1) : std::string();
}

Argv Apt::compare(const std::string& a, const std::string& b) const
{
    return { "dpkg", "--compare-versions", a, "lt", b };
}

std::optional<int> Apt::compareFrom(const std::string&, int exitCode) const
{
    return exitCode == 0 ? -1 : exitCode == 1 ? std::optional(1) : std::nullopt; // "a lt b": 1 = not less
}

Argv Apt::heldList() const
{
    return { "apt-mark", "showhold" };
}

Argv Apt::hold(const fleet::PackageRef& installed) const
{
    return { "apt-mark", "hold", installed.name };
}

Argv Apt::letGo(const std::string& name) const
{
    return { "apt-mark", "unhold", name };
}

Argv Apt::removalPreview(const std::vector<std::string>& installed) const
{
    Argv argv = { "apt-get", "-s", "-q", "-o", "Debug::NoLocking=1", "remove" };

    argv.insert(argv.end(), installed.begin(), installed.end());
    return argv;
}

// "Remv curl [8.14.1-2]", or "Remv libc6:i386 [2.41]" for another architecture. The count above them has to fit.
std::optional<PackageManager::Names> Apt::goes(const std::string& output, const std::string&) const
{
    Names all;
    std::int64_t lines = 0;
    std::int64_t counted = -1;

    for (const std::string& line : Text::split(output, '\n'))
    {
        const auto words = Text::split(line, ' ');

        // "0 upgraded, 0 newly installed, 2 to remove and 0 not upgraded."
        if (line.ends_with(" not upgraded.") && words.size() > 6 && words[6] == "to")
        {
            if (!Text::toInt64(words[5], &counted))
            {
                return std::nullopt;
            }
        }

        if (words.size() < 2 || words[0] != "Remv")
        {
            continue;
        }

        const std::string name = words[1].substr(0, words[1].find(':'));

        if (!fleet::Packages::validName(name))
        {
            return std::nullopt;
        }

        ++lines;
        all.insert(name);
    }

    return lines == counted ? std::optional(all) : std::nullopt;
}

} // namespace updraft::os_packages
