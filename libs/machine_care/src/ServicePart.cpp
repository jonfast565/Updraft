#include "updraft/machine_care/ServicePart.h"

#include "updraft/machine_care/SystemServices.h"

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
    const auto found = m_services->find(item.service);

    if (!found.trouble.empty())
    {
        return { { found.trouble == "unsupported" ? Is::Impossible : Is::Unknown, found.trouble }, {} };
    }

    if (!found.service)
    {
        return { item.running ? SystemState{ Is::Impossible, "no-service" } : SystemState{ Is::InPlace, "" }, {} };
    }

    const Service& service = *found.service;
    const Json now = Json()
                         .set("up", SystemServices::up(service))
                         .set("start", service.forbidden ? "forbidden" : word(service.atStart));

    if (!service.fixed.empty())
    {
        return { { Is::Impossible, service.fixed }, now };
    }

    if (service.state == ServiceState::Unknown || service.state == ServiceState::Busy ||
        service.atStart == AtStart::Unknown)
    {
        return { { Is::Unknown, service.state == ServiceState::Busy ? "busy" : "not-told" }, now };
    }

    const bool starts = service.atStart == AtStart::Fixed || (service.atStart == AtStart::On) == item.running;

    return { { starts && SystemServices::up(service) == item.running ? Is::InPlace : Is::Differs, "" }, now };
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
