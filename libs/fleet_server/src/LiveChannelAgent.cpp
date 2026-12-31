#include "LiveChannelAgent.h"

#include "FleetFields.h"
#include "updraft/base/Json.h"

LiveChannelAgent LiveChannelAgent::of(const updraft::base::Json& fields)
{
    LiveChannelAgent agent;

    if (const std::string& machine = fields["machine"].asString(); FleetFields::machineId(machine))
    {
        agent.machine = machine;
    }

    for (const updraft::base::Json& g : fields["host_groups"].array())
    {
        agent.groups.push_back(g.asString());
    }

    return agent;
}
