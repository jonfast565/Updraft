#pragma once
#include "updraft/model/Export.h"

#include <QDateTime>
#include <QJsonObject>
#include <QSet>
#include <QString>
#include <QTime>
#include <optional>

namespace updraft {

// "Only run automatic updates between 02:00 and 05:00 on weekdays". Windows may cross midnight (22:00-04:00): the
// *start* day decides whether the window applies, so "sat 22:00-04:00" covers Saturday night into Sunday morning.
struct UPDRAFT_MODEL_EXPORT MaintenanceWindow {
    bool enabled = false;
    QTime start, end;
    QSet<int> days;        // Qt::DayOfWeek 1..7; empty = every day

    bool contains(const QDateTime &local) const;
    // The first moment at or after `from` that is inside the window (`from` itself when it is already inside).
    QDateTime nextStart(const QDateTime &from) const;
    // {"start":"02:00","end":"05:00","days":["mon","tue"]}; start == end means "always"
    static std::optional<MaintenanceWindow> fromJson(const QJsonObject &o, QString *error);
};

// When installing is allowed. Used the same way by a policy (the publisher: "not before Saturday 02:00", per host
// group) and by an agent config (the admin: "Sundays at 03:00"), so a fleet console and a local admin speak one language.
//   {"install_at": "2026-12-20T02:00:00Z"}            not before this moment; with a UTC offset it is absolute,
//                                                     without one it is the machine's local time
//   {"days": ["sat","sun"], "at": "03:00", "duration_minutes": 120}   a weekly slot (days optional = every day)
// Both may be given: both must hold.
struct UPDRAFT_MODEL_EXPORT InstallSchedule {
    std::optional<QDateTime> notBefore;
    MaintenanceWindow slot;                // enabled = a weekly slot

    bool empty() const { return !notBefore && !slot.enabled; }
    bool allows(const QDateTime &now) const;
    // `now` when installing is allowed, else the next moment it will be.
    QDateTime nextAllowed(const QDateTime &now) const;
    static std::optional<InstallSchedule> fromJson(const QJsonObject &o, QString *error);
    static std::optional<QDateTime> parseTime(const QString &text);   // ISO 8601; no offset = local time
};

} // namespace updraft
