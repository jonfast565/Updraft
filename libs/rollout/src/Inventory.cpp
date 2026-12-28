#include "updraft/rollout/Inventory.h"

#include "updraft/model/Rollout.h"

#include <algorithm>
#include <cmath>

namespace updraft::rollout
{

bool Inventory::Machine::in(const std::vector<std::string>& names) const
{
    const auto matches = [&](const std::string& g)
    {
        return std::ranges::find(names, g) != names.end();
    };

    return std::ranges::any_of(groups, matches);
}

Inventory Inventory::fromJson(const base::Json& list)
{
    Inventory out;

    for (const base::Json& o : list.array())
    {
        Machine machine;
        machine.id = o["id"].asString();

        if (machine.id.empty())
        {
            continue;
        }

        const std::string& presence = o["presence"].asString();

        machine.offline = presence != "Online" && presence != "Stale";

        for (const base::Json& g : o["host_groups"].array())
        {
            machine.groups.push_back(g.asString());
        }

        for (const base::Json& p : o["products"].array())
        {
            machine.products[p["product"].asString()] = { p["installed"].asString(), p["channel"].asString() };
        }

        out.machines.push_back(std::move(machine));
    }

    return out;
}

const Inventory::Machine* Inventory::find(const std::string& id) const
{
    const auto hasId = [&](const Machine& m)
    {
        return m.id == id;
    };

    const auto it = std::ranges::find_if(machines, hasId);

    return it == machines.end() ? nullptr : &*it;
}

} // namespace updraft::rollout
