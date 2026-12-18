#include "updraft/model/InstallSchedule.h"

#include <QJsonArray>
#include <QTimeZone>
#include <QRegularExpression>

namespace updraft {

bool MaintenanceWindow::contains(const QDateTime &local) const
{
    if (!enabled || start == end) return true;
    const QTime t = local.time();
    const int day = local.date().dayOfWeek();
    const int prevDay = day == 1 ? 7 : day - 1;
    auto dayOk = [&](int d) { return days.isEmpty() || days.contains(d); };
    if (start < end) return t >= start && t < end && dayOk(day);
    // crosses midnight: [start, 24:00) belongs to today's window, [00:00, end) to yesterday's
    if (t >= start) return dayOk(day);
    if (t < end) return dayOk(prevDay);
    return false;
}

QDateTime MaintenanceWindow::nextStart(const QDateTime &from) const
{
    if (contains(from)) return from;
    for (int d = 0; d <= 8; ++d) {
        const QDate date = from.date().addDays(d);
        if (!days.isEmpty() && !days.contains(date.dayOfWeek())) continue;
        QDateTime candidate(date, start, from.timeRepresentation());
        if (candidate.isValid() && candidate.time() != start) {
            // the start falls in a daylight-saving gap (02:30 does not exist that day) and Qt moved it forward by the
            // length of the gap, which can be past the end of the window: use the first minute that does exist
            while (candidate.addSecs(-60) > from && contains(candidate.addSecs(-60))) candidate = candidate.addSecs(-60);
        }
        if (candidate > from) return candidate;
    }
    return from.addDays(1);   // unreachable for a valid window
}

std::optional<MaintenanceWindow> MaintenanceWindow::fromJson(const QJsonObject &o, QString *error)
{
    if (o.isEmpty()) return MaintenanceWindow{};
    MaintenanceWindow w;
    w.enabled = true;
    w.start = QTime::fromString(o.value("start").toString(), "HH:mm");
    w.end = QTime::fromString(o.value("end").toString(), "HH:mm");
    if (!w.start.isValid() || !w.end.isValid()) { if (error) *error = QStringLiteral("maintenance_window needs start and end as HH:mm"); return std::nullopt; }
    static const QStringList names = {"mon", "tue", "wed", "thu", "fri", "sat", "sun"};
    for (const QJsonValue &d : o.value("days").toArray()) {
        const int i = names.indexOf(d.toString().left(3).toLower());
        if (i < 0) { if (error) *error = QStringLiteral("unknown day '%1' in maintenance_window").arg(d.toString()); return std::nullopt; }
        w.days.insert(i + 1);
    }
    return w;
}

std::optional<QDateTime> InstallSchedule::parseTime(const QString &text)
{
    // "2026-12-20T02:00" (no seconds) is valid ISO 8601 but Qt wants them: add them when missing
    QString t = text.trimmed();
    static const QRegularExpression noSeconds(QStringLiteral("^\\d{4}-\\d{2}-\\d{2}[T ]\\d{2}:\\d{2}(?=$|Z|[+-]\\d{2}:?\\d{2}$)"));
    if (const auto m = noSeconds.match(t); m.hasMatch()) t.insert(m.capturedEnd(), QStringLiteral(":00"));
    t.replace(u' ', u'T');
    const QDateTime d = QDateTime::fromString(t, Qt::ISODate);
    if (!d.isValid()) return std::nullopt;
    return d;
}

bool InstallSchedule::allows(const QDateTime &now) const
{
    if (notBefore && now < *notBefore) return false;
    return !slot.enabled || slot.contains(now);
}

QDateTime InstallSchedule::nextAllowed(const QDateTime &now) const
{
    QDateTime t = now;
    for (int i = 0; i < 4 && !allows(t); ++i) {
        if (notBefore && t < *notBefore) t = *notBefore;
        if (slot.enabled) t = slot.nextStart(t);
    }
    return t;
}

std::optional<InstallSchedule> InstallSchedule::fromJson(const QJsonObject &o, QString *error)
{
    InstallSchedule s;
    if (o.contains("install_at")) {
        s.notBefore = parseTime(o.value("install_at").toString());
        if (!s.notBefore) { if (error) *error = QStringLiteral("install_at must be a date and time like 2026-12-20T02:00 or 2026-12-20T02:00:00Z"); return std::nullopt; }
    }
    if (o.contains("at") || o.contains("days") || o.contains("duration_minutes")) {
        const QTime at = QTime::fromString(o.value("at").toString(), "HH:mm");
        if (!at.isValid()) { if (error) *error = QStringLiteral("a weekly schedule needs \"at\" as HH:mm"); return std::nullopt; }
        const int minutes = o.value("duration_minutes").toInt(120);
        if (minutes < 1 || minutes > 1439) { if (error) *error = QStringLiteral("duration_minutes must be 1..1439"); return std::nullopt; }
        QJsonObject w{{"start", at.toString("HH:mm")}, {"end", at.addSecs(minutes * 60).toString("HH:mm")}, {"days", o.value("days")}};
        QString why;
        const auto win = MaintenanceWindow::fromJson(w, &why);
        if (!win) { if (error) *error = why.replace(QStringLiteral("maintenance_window"), QStringLiteral("schedule")); return std::nullopt; }
        s.slot = *win;
    }
    if (s.empty()) { if (error) *error = QStringLiteral("a schedule needs install_at or at"); return std::nullopt; }
    return s;
}

} // namespace updraft
