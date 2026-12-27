#include "updraft/agent/ServicePart.h"

#include "updraft/agent/SystemServices.h"

namespace updraft::agent
{

using base::Json;
using manage::AtStart;
using manage::Service;
using manage::ServiceState;
using Is = SystemState::Is;

const char* ServicePart::word(AtStart a)
{
    return a == AtStart::On ? "on" : a == AtStart::Off ? "off" : a == AtStart::Fixed ? "fixed" : "unknown";
}

SystemPart::Seen ServicePart::look(const SystemItem& item)
{
    const auto f = m_services->find(item.service);

    if (!f.trouble.empty())
    {
        return { { f.trouble == "unsupported" ? Is::Impossible : Is::Unknown, f.trouble }, {} };
    }

    if (!f.service)
    {
        return { item.running ? SystemState{ Is::Impossible, "no-service" } : SystemState{ Is::InPlace, "" }, {} };
    }

    const Service& s = *f.service;
    const Json now = Json().set("up", SystemServices::up(s)).set("start", s.forbidden ? "forbidden" : word(s.atStart));

    if (!s.fixed.empty())
    {
        return { { Is::Impossible, s.fixed }, now };
    }

    if (s.state == ServiceState::Unknown || s.state == ServiceState::Busy || s.atStart == AtStart::Unknown)
    {
        return { { Is::Unknown, s.state == ServiceState::Busy ? "busy" : "not-told" }, now };
    }

    const bool starts = s.atStart == AtStart::Fixed || (s.atStart == AtStart::On) == item.running;
    return { { starts && SystemServices::up(s) == item.running ? Is::InPlace : Is::Differs, "" }, now };
}

SystemPart::Done ServicePart::apply(const SystemItem& item, const Json&)
{
    const std::string why = m_services->bring(item.service, item.running, item.running ? AtStart::On : AtStart::Off);
    return { why.empty(), why };
}

SystemPart::Done ServicePart::restore(const SystemItem& item, const Json& before)
{
    if (!before.isObject())
    {
        return {}; // it was not there
    }

    const std::string& start = before["start"].asString();
    std::string why = m_services->bring(item.service, before["up"].asBool(),
                                        start == "on"                            ? AtStart::On
                                        : start == "off" || start == "forbidden" ? AtStart::Off
                                                                                 : AtStart::Fixed);

    if (why.empty() && start == "forbidden")
    {
        why = m_services->forbid(item.service);
    }

    return { why.empty() || why == "no-service", why };
}

} // namespace updraft::agent
