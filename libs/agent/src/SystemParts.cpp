#include "updraft/agent/SystemParts.h"

#include "updraft/agent/LinuxFirewall.h"
#include "updraft/agent/LinuxScreenLock.h"
#include "updraft/agent/LinuxUpdates.h"
#include "updraft/agent/MacFirewall.h"
#include "updraft/agent/MacUpdates.h"
#include "updraft/agent/PreferencePart.h"
#include "updraft/agent/RegistryPart.h"
#include "updraft/agent/WindowsFirewall.h"
#include "updraft/agent/WindowsScreenLock.h"
#include "updraft/agent/WindowsUpdates.h"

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
