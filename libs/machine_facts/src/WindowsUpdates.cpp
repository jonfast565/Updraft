#include "updraft/machine_facts/WindowsUpdates.h"

namespace updraft::agent
{

using base::Json;
using Is = SystemState::Is;

SystemPart::Seen WindowsUpdates::look(const SystemItem&)
{
    if (!m_host.registry)
    {
        return { { Is::Impossible, "not-here" }, {} };
    }

    const Json now = read(key(), { "NoAutoUpdate", "AUOptions" });
    const auto off = m_host.number(key(), "NoAutoUpdate");
    const auto how = m_host.number(key(), "AUOptions");

    if (m_host.updatesOff())
    {
        return { { Is::Failed, "service-off" }, now };
    }

    if (off.value_or(0) == 0 && how.value_or(4) == 4)
    {
        return { { Is::InPlace, "" }, now };
    }

    return { { Is::Differs, "" }, now, m_host.managed };
}

SystemPart::Done WindowsUpdates::apply(const SystemItem&, const Json&)
{
    return put(key(), { { "NoAutoUpdate", 0 }, { "AUOptions", 4 } });
}

} // namespace updraft::agent
