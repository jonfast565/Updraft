#include "CertificateWatch.h"

using updraft::base::Time;
using updraft::base::TimePoint;

std::vector<AlertEvent> CertificateWatch::events(TimePoint now) const
{
    const auto until = m_approver.until();

    if (!until || now < *until - kBefore)
    {
        return {};
    }

    const std::string day = Time::toIso(*until).substr(0, 10);
    return
    {
        {
            "certificate:end",
            {},
            Time::toIso(*until - kBefore),
            (now < *until ? "it ends on " : "it ended on ") + day + ": grant the new one in Keys"
        }
    };
}
