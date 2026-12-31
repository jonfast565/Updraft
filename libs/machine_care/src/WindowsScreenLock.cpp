#include "updraft/machine_care/WindowsScreenLock.h"

namespace updraft::agent
{

using base::Json;
using Is = SystemState::Is;

SystemPart::Seen WindowsScreenLock::look(const SystemItem& i)
{
    if (!m_host.registry)
    {
        return { { Is::Impossible, "not-here" }, {} };
    }

    const Json now = read(key(), { "InactivityTimeoutSecs" });
    const std::int64_t seconds = m_host.number(key(), "InactivityTimeoutSecs").value_or(0);

    if (seconds > 0 && seconds <= i.minutes * 60)
    {
        return { { m_host.restartDue() ? Is::Restart : Is::InPlace, "" }, now };
    }

    return { { Is::Differs, "" }, now, m_host.managed && seconds > 0 };
}

SystemPart::Done WindowsScreenLock::apply(const SystemItem& i, const Json&)
{
    const Done done = put(key(), { { "InactivityTimeoutSecs", i.minutes * 60 } });

    if (done.ok)
    {
        m_host.wantRestart();
    }

    return done;
}

} // namespace updraft::agent
