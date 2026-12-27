#include "LiveChannelAgent.h"

#include "FleetFields.h"
#include "updraft/base/Json.h"

LiveChannelAgent LiveChannelAgent::of(const updraft::base::Json& fields)
{
    LiveChannelAgent a;

    if (const std::string& m = fields["machine"].asString(); FleetFields::machineId(m))
    {
        a.machine = m;
    }

    for (const updraft::base::Json& g : fields["host_groups"].array())
    {
        a.groups.push_back(g.asString());
    }

    return a;
}
