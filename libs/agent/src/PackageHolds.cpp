#include "updraft/agent/PackageHolds.h"

#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Packages.h"

#include <algorithm>
#include <cctype>

namespace updraft::agent
{

using base::Text;
using Argv = PackageManager::Argv;
using Kind = PackageManager::Kind;

bool PackageHolds::can(Kind k)
{
    return !list(k).empty();
}

std::string PackageHolds::needs(Kind k)
{
    return k == Kind::Dnf ? "python3-dnf-plugin-versionlock" : "";
}

Argv PackageHolds::list(Kind k)
{
    switch (k)
    {
    case Kind::Apt:
        return { "apt-mark", "showhold" };
    case Kind::Dnf:
        return { "dnf", "-q", "-C", "versionlock", "list" };
    case Kind::Zypper:
        return { "zypper", "-q", "locks" };
    case Kind::Yum: // writes its locks in another way, and its systems are no longer supported
    case Kind::Brew:
    case Kind::Winget:
    case Kind::Pkgman:
        break;
    }

    return {};
}

// dnf 4 given a name alone locks every version it can find, newer ones, too: so it gets the exact one.
Argv PackageHolds::hold(Kind k, const fleet::PackageRef& installed)
{
    switch (k)
    {
    case Kind::Apt:
        return { "apt-mark", "hold", installed.name };
    case Kind::Dnf:
        return { "dnf", "-y", "versionlock", "add", installed.name + "-" + installed.version };
    case Kind::Zypper:
        return { "zypper", "-n", "addlock", installed.name };
    case Kind::Yum: // writes its locks in another way, and its systems are no longer supported
    case Kind::Brew:
    case Kind::Winget:
    case Kind::Pkgman:
        break;
    }

    return {};
}

Argv PackageHolds::letGo(Kind k, const std::string& name)
{
    switch (k)
    {
    case Kind::Apt:
        return { "apt-mark", "unhold", name };
    case Kind::Dnf:
        return { "dnf", "-y", "-C", "versionlock", "delete", name };
    case Kind::Zypper:
        return { "zypper", "-n", "removelock", name };
    case Kind::Yum: // writes its locks in another way, and its systems are no longer supported
    case Kind::Brew:
    case Kind::Winget:
    case Kind::Pkgman:
        break;
    }

    return {};
}

std::optional<std::set<std::string>> PackageHolds::read(Kind k, const std::string& output)
{
    if (!can(k))
    {
        return std::nullopt;
    }

    std::set<std::string> all;

    for (const std::string& line : Text::split(output, '\n'))
    {
        const std::string text = Text::trimmed(line);
        std::string name = text;

        if (k == Kind::Zypper)
        {
            name = zypperName(text);
        }
        else if (k != Kind::Apt)
        {
            name = dnf5Name(text);
            name = name.empty() ? dnfName(text) : name;
        }

        if (fleet::Packages::validName(name))
        {
            all.insert(name);
        }
    }

    return all;
}

std::string PackageHolds::dnf5Name(const std::string& line)
{
    static const std::string head = "Package name: ";

    return line.starts_with(head) ? line.substr(head.size()) : std::string();
}

// The name ends at the dash before the epoch: digits, then a colon. A line with "!" keeps a version away: no hold.
std::string PackageHolds::dnfName(const std::string& line)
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

std::string PackageHolds::zypperName(const std::string& line)
{
    const auto cells = Text::split(line, '|');
    std::int64_t number = 0;

    return cells.size() >= 3 && Text::toInt64(Text::trimmed(cells[0]), &number) ? Text::trimmed(cells[1])
                                                                                : std::string();
}

std::optional<std::string> PackageHolds::ask(const Argv& argv) const
{
    const std::string program =
        argv.empty() ? std::string() : PackageManager::find(argv[0], PackageManager::toolDirs(m_kind, m_dirs));

    if (program.empty())
    {
        return std::nullopt;
    }

    base::Process::Options options;
    options.timeoutMs = 120000;
    options.mergeStderr = false;
    options.discardStderr = true;
    options.environment = PackageManager::environment(m_kind);
#ifndef _WIN32
    options.workingDir = "/";
#endif

    const auto said = base::Process::run(program, { argv.begin() + 1, argv.end() }, options);

    return said.ok() ? std::optional(said.output) : std::nullopt;
}

std::optional<std::set<std::string>> PackageHolds::now() const
{
    const auto said = ask(list(m_kind));

    return said ? read(m_kind, *said) : std::nullopt;
}

void PackageHolds::set(const fleet::PackageRef& installed) const
{
    ask(hold(m_kind, installed));
}

void PackageHolds::lift(const std::string& name) const
{
    ask(letGo(m_kind, name));
}

void PackageHolds::liftAll(const std::set<std::string>& names, const std::string& manager)
{
    const auto kind = names.empty() ? std::nullopt : PackageManager::detect(manager);

    if (!kind)
    {
        return;
    }

    const PackageHolds holds(*kind, {});
    for (const std::string& name : names)
    {
        holds.lift(name);
    }
}

} // namespace updraft::agent
