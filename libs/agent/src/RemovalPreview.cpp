#include "updraft/agent/RemovalPreview.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/Packages.h"

namespace updraft::agent
{

using base::Text;
using Kind = PackageManager::Kind;

PackageManager::Argv RemovalPreview::ask(Kind k, const std::vector<std::string>& installed)
{
    PackageManager::Argv argv;

    if (k == Kind::Apt)
    {
        argv = { "apt-get", "-s", "-q", "-o", "Debug::NoLocking=1", "remove" };
    }
    else if (k == Kind::Dnf || k == Kind::Yum || k == Kind::Zypper)
    {
        argv = { "rpm", "-e", "--test" };
    }
    else
    {
        return {};
    }

    argv.insert(argv.end(), installed.begin(), installed.end());
    return argv;
}

bool RemovalPreview::answered(Kind k, int exitCode)
{
    return exitCode == 0 || (k != Kind::Apt && exitCode == 1);
}

std::optional<std::set<std::string>> RemovalPreview::alongside(Kind k, const std::string& output,
                                                               const std::string& errors,
                                                               const std::vector<std::string>& named)
{
    auto all = k == Kind::Apt ? fromApt(output) : fromRpm(errors);

    if (!all)
    {
        return std::nullopt;
    }

    for (const std::string& name : named)
    {
        all->erase(name);
    }

    return all;
}

// "Remv curl [8.14.1-2]", or "Remv libc6:i386 [2.41]" for another architecture. The count above them has to fit.
std::optional<std::set<std::string>> RemovalPreview::fromApt(const std::string& output)
{
    std::set<std::string> all;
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

// Nothing at all, or "error: Failed dependencies:" and a line for each: "\tcurl is needed by (installed)
// rpm-6.1.0-1.x".
std::optional<std::set<std::string>> RemovalPreview::fromRpm(const std::string& errors)
{
    static const std::string needed = " is needed by (installed) ";
    std::set<std::string> all;

    for (const std::string& line : Text::split(errors, '\n'))
    {
        const std::string text = Text::trimmed(line);

        if (text.empty() || text == "error: Failed dependencies:")
        {
            continue;
        }

        const auto at = text.rfind(needed);
        const std::string name = at == std::string::npos ? std::string() : rpmName(text.substr(at + needed.size()));

        if (name.empty())
        {
            return std::nullopt;
        }

        all.insert(name);
    }

    return all;
}

std::string RemovalPreview::rpmName(const std::string& nevra)
{
    const auto release = nevra.rfind('-');
    const auto version =
        release == std::string::npos || release == 0 ? std::string::npos : nevra.rfind('-', release - 1);
    const std::string name = version == std::string::npos ? std::string() : nevra.substr(0, version);

    return fleet::Packages::validName(name) ? name : std::string();
}

} // namespace updraft::agent
