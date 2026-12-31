#include "updraft/machine_facts/BootMark.h"

#include "system/FactSource.h"

namespace updraft::agent
{

BootMark BootMark::now()
{
    return FactSource::here().boot();
}

bool BootMark::another(const BootMark& then, const BootMark& now)
{
    if (!then.id.empty() && !now.id.empty())
    {
        return then.id != now.id;
    }

    return now.uptimeMs < then.uptimeMs;
}

} // namespace updraft::agent
