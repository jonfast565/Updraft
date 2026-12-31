#include "updraft/os_packages/PackageManager.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/rule_lang/Packages.h"

#include <algorithm>

namespace updraft::os_packages
{

using base::Text;

std::vector<std::string> PackageManager::folders(const std::vector<std::string>& override) const
{
    return override.empty() ? ownFolders() : override;
}

std::vector<std::string> PackageManager::ownFolders() const
{
#ifdef _WIN32
    return {};
#else
    return { "/usr/bin", "/bin", "/usr/sbin", "/sbin" };
#endif
}

base::Environment PackageManager::environment() const
{
#ifdef _WIN32
    base::Environment env = base::Environment::scrubbed("windows");

    const auto first = folders();
    if (!first.empty())
    {
        env.insert("PATH", env.value("PATH") + ";" + first.front());
    }
#else
    base::Environment env = base::Environment::scrubbed("linux");

    env.insert("PATH", Text::join(folders(), ":"));
#endif

    return env;
}

std::string PackageManager::spec(const fleet::PackageRef& ref) const
{
    return ref.version.empty() ? ref.name : ref.name + "=" + ref.version;
}

PackageManager::Argv PackageManager::with(Argv head, const Refs& refs) const
{
    for (const fleet::PackageRef& ref : refs)
    {
        head.push_back(spec(ref));
    }

    return head;
}

PackageManager::Argv PackageManager::withNames(Argv head, const Refs& refs)
{
    for (const fleet::PackageRef& ref : refs)
    {
        head.push_back(ref.name);
    }

    return head;
}

std::string PackageManager::heldName(const std::string& line) const
{
    return line;
}

std::optional<PackageManager::Names> PackageManager::heldFrom(const std::string& output) const
{
    if (!canHold())
    {
        return std::nullopt;
    }

    Names all;

    for (const std::string& line : Text::split(output, '\n'))
    {
        const std::string name = heldName(Text::trimmed(line));
        if (fleet::Packages::validName(name))
        {
            all.insert(name);
        }
    }

    return all;
}

std::optional<PackageManager::Names> PackageManager::goesAlong(const std::string& output, const std::string& errors,
                                                               const std::vector<std::string>& named) const
{
    auto all = goes(output, errors);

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

std::string PackageManager::find(const std::string& tool, const std::vector<std::string>& folders)
{
#ifdef _WIN32
    const std::string exe = tool + ".exe";
#else
    const std::string& exe = tool;
#endif

    for (const std::string& folder : folders)
    {
        const std::string candidate = base::Fs::utf8(base::Fs::path(folder) / exe);
        if (!folder.empty() && !base::Process::findExecutable(candidate).empty())
        {
            return candidate;
        }
    }

    return {};
}

std::optional<int> PackageManager::compareNumbers(const std::string& a, const std::string& b)
{
    const auto parts = Text::split(a, '.');
    const auto otherParts = Text::split(b, '.');
    for (std::size_t i = 0; i < std::max(parts.size(), otherParts.size()); ++i)
    {
        std::int64_t m = 0;
        std::int64_t n = 0;

        if ((i < parts.size() && !Text::toInt64(parts[i], &m)) ||
            (i < otherParts.size() && !Text::toInt64(otherParts[i], &n)) || m < 0 || n < 0)
        {
            return std::nullopt;
        }

        if (m != n)
        {
            return m < n ? -1 : 1;
        }
    }

    return 0;
}

bool PackageManager::sameVersion(const std::string& installed, const std::string& wanted)
{
    if (installed == wanted)
    {
        return true;
    }

    const std::size_t colon = installed.find(':');

    return colon != std::string::npos && wanted.find(':') == std::string::npos && installed.substr(colon + 1) == wanted;
}

} // namespace updraft::os_packages
