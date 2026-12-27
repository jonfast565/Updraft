#include "updraft/fleet/PresenceClassifier.h"

#include "updraft/fleet/Presence.h"

#include <algorithm>

namespace updraft::fleet
{

Presence PresenceClassifier::classify(const std::optional<base::TimePoint>& lastSeen, base::TimePoint now,
                                      int intervalMinutes)
{
    if (!lastSeen)
    {
        return Presence::NeverSeen;
    }

    const std::chrono::minutes interval(std::max(1, intervalMinutes));
    const auto age = now - *lastSeen;

    if (age >= interval * kOfflineIntervals)
    {
        return Presence::Offline;
    }

    if (age >= interval * kStaleIntervals)
    {
        return Presence::Stale;
    }

    return Presence::Online;
}

std::string PresenceClassifier::label(Presence p)
{
    switch (p)
    {
    case Presence::Online:
        return "Online";
    case Presence::Stale:
        return "Stale";
    case Presence::Offline:
        return "Offline";
    case Presence::NeverSeen:
        return "Never seen";
    }

    return {};
}

} // namespace updraft::fleet
