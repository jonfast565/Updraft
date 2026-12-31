#include "updraft/machine_care/ServiceManager.h"

#include "services/HaikuService.h"
#include "services/LaunchdService.h"
#include "services/SystemdService.h"
#include "services/WindowsService.h"
#include "updraft/base/Platform.h"

#include <utility>

namespace updraft::agent
{

ServiceManager::ServiceManager(Account account)
    : m_account(std::move(account))
{}

ServiceManager::~ServiceManager() = default;

std::unique_ptr<ServiceManager> ServiceManager::forSystem(base::Os os, Account account)
{
    switch (os)
    {
    case base::Os::Windows:
        return std::make_unique<WindowsService>(std::move(account));
    case base::Os::MacOS:
        return std::make_unique<LaunchdService>(std::move(account));
    case base::Os::Haiku:
        return std::make_unique<HaikuService>(std::move(account));
    case base::Os::Linux:
    case base::Os::Unknown:
        break;
    }

    return std::make_unique<SystemdService>(std::move(account));
}

std::unique_ptr<ServiceManager> ServiceManager::here()
{
    return forSystem(base::Platform::currentOs(), { base::Platform::homeDir(), base::Platform::userId() });
}

} // namespace updraft::agent
