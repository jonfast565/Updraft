// +--------------------------------------------------------------------------------------------------+
// | File:        FleetEvents.h                                                                       |
// | Description: Turns the difference between two snapshots into notifications.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/Export.h"
#include "updraft/console_core/FleetSnapshot.h"
#include "updraft/ui_style/Notification.h"
#include "updraft/ui_style/NotificationCategory.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QList>
#include <QStringList>

namespace updraft::fleet_ui
{

// Turns the difference between two snapshots into notifications. A machine that is new in the later snapshot never
// raises a presence event, and the first snapshot after connecting is only a baseline: nothing is announced for how the
// fleet already was.
class UPDRAFT_CONSOLE_CORE_EXPORT FleetEvents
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
    static bool down(const QString& p);
    static QStringList namesOf(const FleetSnapshot& s, QStringList ids);

    static void presenceEvents(const FleetSnapshot& a, const FleetSnapshot& b, QList<notify::Notification>* out);
    static void complianceEvents(const FleetSnapshot& a, const FleetSnapshot& b, QList<notify::Notification>* out);
    static void rolloutEvents(const FleetSnapshot& a, const FleetSnapshot& b, QList<notify::Notification>* out);
};

} // namespace updraft::fleet_ui
