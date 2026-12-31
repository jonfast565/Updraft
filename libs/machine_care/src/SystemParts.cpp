#include "updraft/machine_care/SystemParts.h"

#include "updraft/machine_care/LinuxFirewall.h"
#include "updraft/machine_care/LinuxScreenLock.h"
#include "updraft/machine_care/MacFirewall.h"
#include "updraft/machine_care/PreferencePart.h"
#include "updraft/machine_care/RegistryPart.h"
#include "updraft/machine_care/WindowsFirewall.h"
#include "updraft/machine_care/WindowsScreenLock.h"
#include "updraft/machine_facts/LinuxUpdates.h"
#include "updraft/machine_facts/MacUpdates.h"
#include "updraft/machine_facts/WindowsUpdates.h"

namespace updraft::agent
{

using Kind = SystemItem::Kind;

SystemKeeper::Parts SystemParts::here(const SystemKeeper::Cancelled& cancelled, const std::vector<std::string>& ours)
{
    const SystemHost host(PostureCollector::processExec(cancelled));

#if defined(_WIN32)
    const WindowsHost win = windows();
    return
    {
        { Kind::Firewall, WindowsFirewall::here(ours) },
        { Kind::ScreenLock, std::make_shared<WindowsScreenLock>(win) },
        { Kind::Updates, std::make_shared<WindowsUpdates>(win) },
        { Kind::Registry, std::make_shared<RegistryPart>(win) }
    };
#elif defined(__APPLE__)
    return
    {
        { Kind::Firewall, std::make_shared<MacFirewall>(host) },
        { Kind::Updates, std::make_shared<MacUpdates>(host) },
        { Kind::Preference, std::make_shared<PreferencePart>(host) }
    };
#elif defined(__linux__)
    return
    {
        { Kind::Firewall, std::make_shared<LinuxFirewall>(host, ours) },
        { Kind::ScreenLock, std::make_shared<LinuxScreenLock>(host) },
        { Kind::Updates, std::make_shared<LinuxUpdates>(host) }
    };
#else
    return {};
#endif
}

} // namespace updraft::agent
