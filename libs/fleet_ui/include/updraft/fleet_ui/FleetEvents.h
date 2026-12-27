#pragma once
#include "updraft/fleet_ui/Export.h"
#include "updraft/ui_style/Notifier.h"

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>

namespace updraft::fleet_ui
{

// What the console knew at one poll, reduced to what can change into an event.
struct FleetSnapshot
{
    QHash<QString, QString> presence;        // machine id -> Online / Stale / Offline / NeverSeen
    QHash<QString, QString> names;           // machine id -> display name
    QSet<QString> failing;                   // "machine|rule"
    QHash<QString, QString> ruleTitles;      // rule id -> title
    QHash<QString, QString> trippedCommands; // command id -> description, for commands over the failure threshold
};

// Turns the difference between two snapshots into notifications. A machine that is new in the later snapshot never
// raises a presence event, and the first snapshot after connecting is only a baseline: nothing is announced for how the
// fleet already was.
class UPDRAFT_FLEET_UI_EXPORT FleetEvents
{
public:
    static constexpr auto kPresence = "presence";
    static constexpr auto kCompliance = "compliance";
    static constexpr auto kRollouts = "rollouts";
    static constexpr auto kRings = "rings"; // raised by RolloutPlans
    static constexpr auto kConnection = "connection";
    static constexpr auto kCertificates = "certificates"; // raised by CertificateKeeper
    static constexpr auto kResults = "results";           // raised by ResultsDesk

    static FleetSnapshot snapshot(const QJsonArray& machines, const QJsonObject& compliance,
                                  const QJsonArray& commands);
    static QList<notify::Notification> diff(const FleetSnapshot& before, const FleetSnapshot& after);
    static QList<notify::NotificationCategory> categories();
    static notify::Notification connectionLost(const QString& why);
    static notify::Notification connectionRestored();

private:
    static void presenceEvents(const FleetSnapshot& a, const FleetSnapshot& b, QList<notify::Notification>* out);
    static void complianceEvents(const FleetSnapshot& a, const FleetSnapshot& b, QList<notify::Notification>* out);
    static void rolloutEvents(const FleetSnapshot& a, const FleetSnapshot& b, QList<notify::Notification>* out);
};

} // namespace updraft::fleet_ui
