#include "updraft/fleet/WakePlan.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;

namespace
{

std::string nameOf(const Json& m)
{
    return m["name"].asString().empty() ? m["id"].asString().substr(0, 12) : m["name"].asString();
}

} // namespace

bool WakePlan::read(const Json& answer, WakePlan* out)
{
    if (!answer["machines"].isArray())
    {
        return false;
    }

    WakePlan plan;

    for (const Json& m : answer["machines"].array())
    {
        if (!m["id"].isString())
        {
            return false;
        }

        plan.add(m);
    }

    *out = std::move(plan);
    return true;
}

void WakePlan::add(const Json& m)
{
    const std::string &id = m["id"].asString(), &network = m["network"].asString();
    const auto miss = [&](const std::string& why)
    {
        missing.push_back({ id, nameOf(m), why });
    };

    if (m["presence"].asString() == "Online")
    {
        return miss("is online");
    }

    Wake wake;

    std::string why;
    if (network.empty() || !Wake::read(Json().set("macs", m["macs"]), &wake, &why))
    {
        return miss("has not reported how to wake it (report.wake)");
    }

    const Json& sender = m["sender"];

    if (sender["id"].asString().empty())
    {
        return miss("has no machine online on the network " + network + " that may wake others (wake.send)");
    }

    auto to = std::find_if(sends.begin(), sends.end(),
                           [&](const Send& s)
                           {
                               return s.sender == sender["id"].asString() && s.network == network &&
                                      s.wake.macs.size() + wake.macs.size() <= Wake::kMaxAddresses;
                           });

    if (to == sends.end())
    {
        to = sends.insert(sends.end(), { network, sender["id"].asString(), nameOf(sender), {}, {} });
    }

    for (const std::string& mac : wake.macs)
    {
        if (std::find(to->wake.macs.begin(), to->wake.macs.end(), mac) == to->wake.macs.end())
        {
            to->wake.macs.push_back(mac);
        }
    }

    to->machines.push_back(id);
}

} // namespace updraft::fleet
