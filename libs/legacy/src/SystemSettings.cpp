#include "updraft/legacy/SystemSettings.h"

#include "updraft/base/Text.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/FileSettings.h"
#include "updraft/legacy/RegistrySettings.h"
#include "updraft/legacy/ServiceSettings.h"

namespace updraft::legacy
{

using Kind = SystemItem::Kind;
using Service = SystemAccess::Service;

bool SystemSettings::possible(std::string_view path, const Host& host)
{
    const SystemAccess* access = host.system();

    if (!access)
    {
        return false;
    }

    if (path == "system.services")
    {
        return access->services();
    }

    if (path == "system.registry")
    {
        return access->registry() != nullptr;
    }

    return path == "system.apply" || path == "system.files";
}

SystemKeeper::Parts SystemSettings::parts(Host& host, const std::string& folder)
{
    SystemKeeper::Parts all;
    const SystemAccess* access = host.system();

    if (!access)
    {
        return all;
    }

    all[Kind::File] = std::make_shared<FileSettings>(host, *access, folder);

    if (access->services())
    {
        all[Kind::Service] = std::make_shared<ServiceSettings>(*access);
    }

    if (Registry* registry = access->registry())
    {
        all[Kind::Registry] = std::make_shared<RegistrySettings>(*registry, host.charset());
    }

    return all;
}

} // namespace updraft::legacy
