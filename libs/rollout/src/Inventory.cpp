#include "updraft/rollout/Inventory.h"

#include "updraft/model/Rollout.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace updraft::rollout
{

bool Inventory::Machine::in(const std::vector<std::string>& names) const
{
    return std::any_of(groups.begin(), groups.end(),
                       [&](const std::string& g)
                       {
                           return std::find(names.begin(), names.end(), g) != names.end();
                       });
}

Inventory Inventory::fromJson(const base::Json& list)
{
    Inventory out;

    for (const base::Json& o : list.array())
    {
        Machine m;
        m.id = o["id"].asString();

        if (m.id.empty())
        {
            continue;
        }

        const std::string& presence = o["presence"].asString();
        m.offline = presence != "Online" && presence != "Stale";

        for (const base::Json& g : o["host_groups"].array())
        {
            m.groups.push_back(g.asString());
        }

        for (const base::Json& p : o["products"].array())
        {
            m.products[p["product"].asString()] = { p["installed"].asString(), p["channel"].asString() };
        }

        out.machines.push_back(std::move(m));
    }

    return out;
}

const Inventory::Machine* Inventory::find(const std::string& id) const
{
    const auto it = std::find_if(machines.begin(), machines.end(),
                                 [&](const Machine& m)
                                 {
                                     return m.id == id;
                                 });
    return it == machines.end() ? nullptr : &*it;
}

int Members::bucket(const Plan& p, const std::string& machine)
{
    return Rollout::bucket(machine, "command", p.id);
}

std::vector<std::string> Members::through(const Plan& p, int ring, const Inventory& inv)
{
    const std::vector<std::string> groups = p.groupsThrough(ring);
    const int percent = p.percentThrough(ring);
    std::vector<std::string> out;

    for (const Inventory::Machine& m : inv.machines)
    {
        if (m.in(groups) || bucket(p, m.id) < percent)
        {
            out.push_back(m.id);
        }
    }

    return out;
}

std::vector<std::string> Members::added(const Plan& p, int ring, const Inventory& inv)
{
    const std::vector<std::string> named = p.addressed();
    const std::set<std::string> done(named.begin(), named.end());
    std::vector<std::string> out = through(p, ring, inv);
    std::erase_if(out,
                  [&](const std::string& m)
                  {
                      return done.count(m) > 0;
                  });
    return out;
}

std::string Members::Reach::text() const
{
    return (estimate ? "about " : "") + std::to_string(machines);
}

Members::Reach Members::reachThrough(const Plan& p, int ring, const Inventory& inv)
{
    if (ring < 0)
    {
        return {};
    }

    if (!p.version)
    {
        return { int(through(p, ring, inv).size()), false };
    }

    // A pin reaches a group's machines on every channel; the percentage only the rest of this channel.
    const std::vector<std::string> groups = p.groupsThrough(ring);
    const int percent = p.percentThrough(ring);
    int pinned = 0, pool = 0;

    for (const Inventory::Machine& m : inv.machines)
    {
        const auto it = m.products.find(p.version->product);

        if (it == m.products.end())
        {
            continue;
        }

        if (m.in(groups))
        {
            ++pinned;
        }
        else if (it->second.channel == p.version->channel)
        {
            ++pool;
        }
    }

    return { pinned + int(std::lround(pool * percent / 100.0)), percent > 0 && percent < 100 };
}

Members::Reach Members::reachOf(const Plan& p, int ring, const Inventory& inv)
{
    const Reach now = reachThrough(p, ring, inv), before = reachThrough(p, ring - 1, inv);
    return { std::max(0, now.machines - before.machines), now.estimate || before.estimate };
}

std::vector<std::string> Members::warnings(const Plan& p, const Inventory& inv)
{
    std::vector<std::string> out;

    for (int i = 0; i < int(p.rings.size()); ++i)
    {
        const Reach r = reachOf(p, i, inv);
        const int need = p.rings[std::size_t(i)].guard.minResults;
        if (r.machines < need)
        {
            out.push_back(p.ringName(i) + " adds " + r.text() + " machine(s) but waits for " + std::to_string(need) +
                          " results: it could only be passed with an override");
        }
    }

    return out;
}

} // namespace updraft::rollout
