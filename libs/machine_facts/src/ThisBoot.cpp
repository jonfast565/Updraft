#include "updraft/machine_facts/ThisBoot.h"

#include "system/FactSource.h"

namespace updraft::agent
{

BootMark ThisBoot::now()
{
    return FactSource::here().boot();
}

} // namespace updraft::agent
