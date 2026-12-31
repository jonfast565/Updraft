#include "updraft/console_core/ScriptReach.h"

#include "updraft/base/Text.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/script_text/ScriptLanguages.h"

#include <QJsonObject>

namespace updraft::fleet_ui
{

using fleet::ScriptLanguages;

namespace
{

QString machineCount(qsizetype n)
{
    return QStringLiteral("%1 machine%2").arg(n).arg(n == 1 ? "" : "s");
}

// The machines `target` names, as far as the console knows them.
QList<QJsonObject> matching(const QJsonArray& machines, const PushTarget& target)
{
    const PushPlan plan = PushPlanner::plan(machines, fleet::CommandAction::RunScript, {}, {}, target);
    const QSet<QString> ids = QSet<QString>(plan.receive.begin(), plan.receive.end()) +
                              QSet<QString>(plan.waiting.begin(), plan.waiting.end());
    QList<QJsonObject> out;

    for (const QJsonValue& v : machines)
    {
        if (ids.contains(v.toObject().value(u"id").toString()))
        {
            out << v.toObject();
        }
    }

    return out;
}

}

ScriptReach ScriptReach::of(const QJsonArray& machines, const PushTarget& target, const QString& interpreter)
{
    ScriptReach reach;

    const auto* language = ScriptLanguages::find(interpreter.toStdString());
    for (const QJsonObject& m : matching(machines, target))
    {
        const QString platform = m.value(u"platform").toString();
        const QString presence = m.value(u"presence").toString();
        const bool known = !platform.isEmpty();
        const bool can = !known || (language && language->runsOn(platform.toStdString()));

        (!can                                                 ? reach.cannot
         : presence == u"Offline" || presence == u"NeverSeen" ? reach.offline
                                                              : reach.run)
            << MachinesModel::displayName(m);
    }

    return reach;
}

QStringList ScriptReach::platforms(const QJsonArray& machines, const PushTarget& target)
{
    QStringList out;

    for (const QJsonObject& m : matching(machines, target))
    {
        if (const QString text = m.value(u"platform").toString(); !text.isEmpty() && !out.contains(text))
        {
            out << text;
        }
    }

    return out;
}

QString ScriptReach::text(const QString& language) const
{
    if (machines() == 0)
    {
        return QStringLiteral("No machines this console knows.");
    }

    QStringList parts{ QStringLiteral("%1 will run it").arg(machineCount(run.size())) };

    if (!offline.isEmpty())
    {
        parts << QStringLiteral("%1 offline (only if back in time)").arg(offline.size());
    }

    if (!cannot.isEmpty())
    {
        parts << QStringLiteral("%1 can't run %2 and will refuse").arg(cannot.size()).arg(language);
    }

    return parts.join(QStringLiteral(" · "));
}

} // namespace updraft::fleet_ui
