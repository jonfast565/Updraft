#include "updraft/legacy/ServiceSettings.h"

#include <algorithm>

namespace updraft::legacy
{

using base::Json;
using Is = SystemState::Is;
using Service = SystemAccess::Service;

SystemPart::Seen ServiceSettings::look(const SystemItem& item)
{
    const Service s = m_access.service(item.service);

    if (!s.trouble.empty())
    {
        return { { Is::Unknown, s.trouble }, {} };
    }

    if (!s.there)
    {
        return { item.running ? SystemState{ Is::Impossible, "no-service" } : SystemState{ Is::InPlace, "" }, {} };
    }

    const Json now = Json().set("up", s.up).set("start", s.start);

    if (!s.fixed.empty())
    {
        return { { Is::Impossible, s.fixed }, now };
    }

    if (s.busy)
    {
        return { { Is::Unknown, "busy" }, now };
    }

    const bool starts = s.start < Service::kAutomatic || (s.start == Service::kAutomatic) == item.running;
    return { { starts && s.up == item.running ? Is::InPlace : Is::Differs, "" }, now };
}

// One that is disabled can't be started, so how it starts comes first; one that runs although it is disabled is
// disabled last.
std::string ServiceSettings::bring(const std::string& name, bool up, int start) const
{
    const Service s = m_access.service(name);

    if (!s.trouble.empty() || !s.there)
    {
        return s.there ? s.trouble : "no-service";
    }

    if (!s.fixed.empty())
    {
        return s.fixed;
    }

    const int first = up && !s.up && start == Service::kDisabled ? Service::kByHand : start;
    std::string why;

    if (first >= Service::kAutomatic && first != s.start)
    {
        why = m_access.setStart(name, first);
    }

    if (why.empty() && up != s.up)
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
