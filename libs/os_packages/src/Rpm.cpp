#include "updraft/os_packages/Rpm.h"

#include "updraft/base/Text.h"
#include "updraft/rule_lang/Packages.h"

namespace updraft::os_packages
{

using base::Text;
using Argv = PackageManager::Argv;

Argv Rpm::query(const std::string& name) const
{
    return { "rpm", "-q", "--qf", "%{EPOCH}:%{VERSION}-%{RELEASE}", name };
}

std::optional<std::string> Rpm::versionFrom(const std::string& output, int exitCode, const std::string&) const
{
    if (exitCode != 0)
    {
        return std::string(); // not installed
    }

    const std::string out = Text::trimmed(output);

    return out.starts_with("(none):") ? out.substr(7) : out;
}

// The versions are plain words (fleet::Packages::validVersion): no quote can end the Lua string.
Argv Rpm::compare(const std::string& a, const std::string& b) const
{
    return { "rpm", "--eval", "%{lua: print(rpm.vercmp(\"" + a + "\", \"" + b + "\"))}" };
}

std::optional<int> Rpm::compareFrom(const std::string& output, int exitCode) const
{
    const std::string out = Text::trimmed(output);

    if (exitCode != 0 || (out != "-1" && out != "0" && out != "1"))
    {
        return std::nullopt;
    }

    return std::stoi(out);
}

bool Rpm::lacksEpoch(const std::string& a, const std::string& b) const
{
    return !Text::contains(a, ":") && Text::contains(b, ":") && !b.starts_with("0:");
}

std::optional<int> Rpm::compareEpochs(const std::string& a, const std::string& b) const
{
    std::int64_t x = 0;
    std::int64_t y = 0;

    const auto read = [](const std::string& v, std::int64_t* n)
    {
        const auto colon = v.find(':');

        return colon == std::string::npos || Text::toInt64(v.substr(0, colon), n);
    };

    if (!read(a, &x) || !read(b, &y))
    {
        return std::nullopt;
    }

    return x == y ? 0 : x < y ? -1 : 1;
}

std::string Rpm::afterEpoch(const std::string& version) const
{
    const auto colon = version.find(':');

    return colon == std::string::npos ? version : version.substr(colon + 1);
}

Argv Rpm::removalPreview(const std::vector<std::string>& installed) const
{
    Argv argv = { "rpm", "-e", "--test" };

    argv.insert(argv.end(), installed.begin(), installed.end());
    return argv;
}

// Nothing at all, or "error: Failed dependencies:" and a line for each: "\tcurl is needed by (installed)
// rpm-6.1.0-1.x".
std::optional<PackageManager::Names> Rpm::goes(const std::string&, const std::string& errors) const
{
    static const std::string needed = " is needed by (installed) ";
    Names all;

    for (const std::string& line : Text::split(errors, '\n'))
    {
        const std::string text = Text::trimmed(line);

        if (text.empty() || text == "error: Failed dependencies:")
        {
            continue;
        }

        const auto at = text.rfind(needed);
        const std::string name = at == std::string::npos ? std::string() : packageName(text.substr(at + needed.size()));

        if (name.empty())
        {
            return std::nullopt;
        }

        all.insert(name);
    }

    return all;
}

std::string Rpm::packageName(const std::string& nevra)
{
    const auto release = nevra.rfind('-');
    const auto version =
        release == std::string::npos || release == 0 ? std::string::npos : nevra.rfind('-', release - 1);
    const std::string name = version == std::string::npos ? std::string() : nevra.substr(0, version);

    return fleet::Packages::validName(name) ? name : std::string();
}

} // namespace updraft::os_packages
