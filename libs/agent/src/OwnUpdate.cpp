#include "updraft/agent/OwnUpdate.h"

#include "updraft/base/BuildVersion.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/github/Release.h"
#include "updraft/uds/Registry.h"
#include "updraft/uds/RegValue.h"

#include <algorithm>
#include <filesystem>

namespace updraft::agent
{

const base::Version& OwnUpdate::running()
{
    static const base::Version version = base::Version::parse(base::BuildVersion::text()).value();
    return version;
}

std::string OwnUpdate::installDir(const AgentConfig& c)
{
    if (!c.ownUpdate.dir.empty())
    {
        return c.ownUpdate.dir;
    }

    const std::filesystem::path bin = base::Fs::path(base::Process::executableDir());
    return bin.filename() == "bin" ? base::Fs::utf8(bin.parent_path()) : std::string();
}

std::string OwnUpdate::refusal(const AgentConfig& c)
{
    if (!c.ownUpdate.enabled)
    {
        return "off";
    }

    const auto matches = [](const ProductConfig& p)
    {
        return p.self || p.name == kId;
    };

    if (std::ranges::any_of(c.products, matches))
    {
        return "own-product";
    }

    if (installDir(c).empty())
    {
        return "place";
    }

    return fromMsi(c) ? "msi" : "";
}

std::string OwnUpdate::refusalText(const std::string& refusal)
{
    if (refusal == "place")
    {
        return "this agent can't update itself: it isn't in a folder named bin";
    }

    if (refusal == "msi")
    {
        return "this agent can't update itself: it was installed from its .msi, and a newer .msi updates it";
    }

    return {};
}

// Windows Installer keeps its own account of its files.
bool OwnUpdate::fromMsi(const AgentConfig& c)
{
    std::string err;
    const auto registry = uds::Registry::open(c.system.sysRoot, &err);
    uds::RegValue by;
    return registry && registry->get("HKLM\\Software\\Updraft", "InstalledBy", &by) && by.data == "msi";
}

std::optional<ProductConfig> OwnUpdate::product(const AgentConfig& c, const std::optional<Grant>& grant)
{
    if (!grant || grant->kind != Grant::Kind::Release || !refusal(c).empty())
    {
        return std::nullopt;
    }

    ProductConfig config;
    config.name = kId;
    config.repo = RepoRef::parse(grant->repo);
    config.installDir = installDir(c);
    config.self = true;
    config.selfConfirmMs = c.ownUpdate.confirmMs;
    config.selfSwapTimeoutMs = c.ownUpdate.timeoutMs;
    return config;
}

} // namespace updraft::agent
