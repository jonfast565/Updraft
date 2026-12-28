#include "updraft/legacy/ServiceSettings.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Json;
using Is = SystemState::Is;
using Service = SystemAccess::Service;

SystemPart::Seen ServiceSettings::look(const SystemItem& item)
{
    const Service service = m_access.service(item.service);

    if (!service.trouble.empty())
    {
        return { { Is::Unknown, service.trouble }, {} };
    }

    if (!service.there)
    {
        return { item.running ? SystemState{ Is::Impossible, "no-service" } : SystemState{ Is::InPlace, "" }, {} };
    }

    const Json now = Json().set("up", service.up).set("start", service.start);

    if (!service.fixed.empty())
    {
        return { { Is::Impossible, service.fixed }, now };
    }

    if (service.busy)
    {
        return { { Is::Unknown, "busy" }, now };
    }

    const bool starts = service.start < Service::kAutomatic || (service.start == Service::kAutomatic) == item.running;

    return { { starts && service.up == item.running ? Is::InPlace : Is::Differs, "" }, now };
}

// One that is disabled can't be started, so how it starts comes first; one that runs although it is disabled is
// disabled last.
std::string ServiceSettings::bring(const std::string& name, bool up, int start) const
{
    const Service service = m_access.service(name);

    if (!service.trouble.empty() || !service.there)
    {
        return service.there ? service.trouble : "no-service";
    }

    if (!service.fixed.empty())
    {
        return service.fixed;
    }

    const int first = up && !service.up && start == Service::kDisabled ? Service::kByHand : start;
    std::string why;

    if (first >= Service::kAutomatic && first != service.start)
    {
        why = m_access.setStart(name, first);
    }

    if (why.empty() && up != service.up)
    {
        why = m_access.run(name, up);
    }

    return why.empty() && first != start ? m_access.setStart(name, start) : why;
}

SystemPart::Done ServiceSettings::apply(const SystemItem& item, const Json& now)
{
    const int start = int(now["start"].asInt(Service::kByHand));

    // As the agent: off is started by hand only, and one that is disabled stays so.
    const std::string why =
        bring(item.service, item.running, item.running ? Service::kAutomatic : std::max(start, Service::kByHand));

    return { why.empty(), why };
}

SystemPart::Done ServiceSettings::restore(const SystemItem& item, const Json& before)
{
    if (!before.isObject())
    {
        return {}; // it was not there
    }

    const std::string why = bring(item.service, before["up"].asBool(), int(before["start"].asInt()));

    return { why.empty() || why == "no-service", why };
}

} // namespace updraft::legacy
