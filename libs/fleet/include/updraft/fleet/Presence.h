#pragma once
#include "updraft/fleet/Export.h"
#include "updraft/base/Time.h"

#include <optional>
#include <string>

namespace updraft::fleet
{

enum class Presence
{
    Online,
    Stale,
    Offline,
    NeverSeen
};

// Classifies a machine by how long ago it last reported, in multiples of its check interval:
// Stale after 3 intervals, Offline after 10.
class UPDRAFT_FLEET_EXPORT PresenceClassifier
{
public:
    static constexpr int kStaleIntervals = 3;
    static constexpr int kOfflineIntervals = 10;

    static Presence classify(const std::optional<base::TimePoint>& lastSeen, base::TimePoint now, int intervalMinutes);
    static std::string label(Presence p); // "Online", "Stale", "Offline", "Never seen"
};

} // namespace updraft::fleet
