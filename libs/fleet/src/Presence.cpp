#include "updraft/fleet/Presence.h"

namespace updraft::fleet {

Presence PresenceClassifier::classify(const QDateTime &lastSeen, const QDateTime &now, int intervalMinutes)
{
    if (!lastSeen.isValid()) return Presence::NeverSeen;
    const qint64 interval = qMax(1, intervalMinutes) * 60;
    const qint64 age = lastSeen.secsTo(now);
    if (age >= interval * kOfflineIntervals) return Presence::Offline;
    if (age >= interval * kStaleIntervals) return Presence::Stale;
    return Presence::Online;
}

QString PresenceClassifier::label(Presence p)
{
    switch (p) {
    case Presence::Online: return QStringLiteral("Online");
    case Presence::Stale: return QStringLiteral("Stale");
    case Presence::Offline: return QStringLiteral("Offline");
    case Presence::NeverSeen: return QStringLiteral("Never seen");
    }
    return {};
}

} // namespace updraft::fleet
