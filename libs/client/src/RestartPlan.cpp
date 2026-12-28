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

    RestartPlan plan;
    plan.command = o["command"].asString();
    plan.by = base::Text::trimmed(o["by"].asString());
    plan.at = *at;
    plan.latest = *latest;
    const std::string& phase = o["phase"].asString();
    plan.phase = phase == "warning" ? Phase::Warning : phase == "restarting" ? Phase::Restarting : Phase::Planned;
    plan.postpone = o["postpone"].asBool(false);

    return plan;
}

} // namespace updraft::client
