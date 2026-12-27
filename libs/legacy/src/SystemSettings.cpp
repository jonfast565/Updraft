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
    const SystemAccess* a = host.system();

    if (!a)
    {
        return false;
    }

    if (path == "system.services")
    {
        return a->services();
    }

    if (path == "system.registry")
    {
        return a->registry() != nullptr;
    }

    return path == "system.apply" || path == "system.files";
}

SystemKeeper::Parts SystemSettings::parts(Host& host, const std::string& folder)
{
    SystemKeeper::Parts all;
    const SystemAccess* a = host.system();

    if (!a)
    {
        return all;
    }

    all[Kind::File] = std::make_shared<FileSettings>(host, *a, folder);

    if (a->services())
    {
        all[Kind::Service] = std::make_shared<ServiceSettings>(*a);
    }

    if (Registry* r = a->registry())
    {
        all[Kind::Registry] = std::make_shared<RegistrySettings>(*r, host.charset());
    }

    return all;
}

} // namespace updraft::legacy
