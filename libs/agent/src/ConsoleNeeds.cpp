#include "updraft/agent/ConsoleNeeds.h"

#include "updraft/uds/Registry.h"
#include "updraft/uds/RegValue.h"
#include "updraft/uds/SystemProbe.h"

namespace updraft::agent
{

using uds::SystemProbe;

const char* ConsoleNeeds::macOs()
{
    return UPDRAFT_NEEDS_MACOS;
}

const char* ConsoleNeeds::glibc()
{
    return UPDRAFT_NEEDS_GLIBC;
}

ConsoleNeeds::Facts ConsoleNeeds::look(std::string_view platform, const uds::SystemContext& system)
{
    const std::string os(platform.substr(0, platform.find('-')));
    Facts facts;
    facts.platform = platform;
    facts.desktop = SystemProbe::hasDesktop(os, system.sysRoot);

    if (os == "linux")
    {
        facts.library = SystemProbe::firstVersion(SystemProbe::commandOutput("ldd --version"));
    }
    else
    {
        facts.version = os == "windows" ? windowsVersion(system) : SystemProbe::osVersion();
    }

    return facts;
}

std::string ConsoleNeeds::windowsVersion(const uds::SystemContext& system)
{
    const auto registry = uds::Registry::open(system.sysRoot, nullptr);
    uds::RegValue build;
    const bool known = registry && registry->get("HKLM\\SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
                                                 "CurrentBuildNumber", &build);

    return known ? "10.0." + build.data : std::string();
}

std::string ConsoleNeeds::lacks(const Facts& facts)
{
    const bool linux = facts.platform.starts_with("linux");
    const std::string& have = linux ? facts.library : facts.version;
    const std::string need = linux ? glibc() : facts.platform.starts_with("windows") ? kWindows : macOs();
    if (!need.empty() && (have.empty() || !SystemProbe::atLeast(have, need)))
    {
        return "old-system";
    }

    return facts.desktop ? "" : "no-desktop";
}

} // namespace updraft::agent
