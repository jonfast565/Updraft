#pragma once
#include "updraft/fleet/Export.h"
#include <QDateTime>
#include <QString>

namespace updraft::fleet {

enum class Presence { Online, Stale, Offline, NeverSeen };

// Classifies a machine by how long ago it last reported, in multiples of its check interval:
// Stale after 3 intervals, Offline after 10.
class UPDRAFT_FLEET_EXPORT PresenceClassifier {
public:
    static constexpr int kStaleIntervals = 3;
    static constexpr int kOfflineIntervals = 10;

    static Presence classify(const QDateTime &lastSeen, const QDateTime &now, int intervalMinutes);
    static QString label(Presence p);   // "Online", "Stale", "Offline", "Never seen"
};

} // namespace updraft::fleet
