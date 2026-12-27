#include "updraft/client/RestartPlan.h"

#include "updraft/base/Text.h"

namespace updraft::client
{

using base::Json;

std::optional<RestartPlan> RestartPlan::read(const Json& o)
{
    const auto at = base::Time::parseIso(o["at"].asString());
    const auto latest = base::Time::parseIso(o["latest"].asString());

    if (!o.isObject() || !at || !latest)
    {
        return std::nullopt;
    }

    RestartPlan p;
    p.command = o["command"].asString();
    p.by = base::Text::trimmed(o["by"].asString());
    p.at = *at;
    p.latest = *latest;
    const std::string& phase = o["phase"].asString();
    p.phase = phase == "warning" ? Phase::Warning : phase == "restarting" ? Phase::Restarting : Phase::Planned;
    p.postpone = o["postpone"].asBool(false);
    return p;
}

} // namespace updraft::client
