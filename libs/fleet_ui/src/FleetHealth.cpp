#include "updraft/fleet_ui/FleetHealth.h"
#include "updraft/fleet_ui/MachinesModel.h"

#include <QJsonObject>

#include <algorithm>

namespace updraft::fleet_ui
{

int FleetHealth::compliantMachines(const QJsonArray& machines)
{
    int n = 0;

    for (const QJsonValue& v : machines)
    {
        const QJsonObject c = v.toObject().value(u"compliance").toObject();
        if (c.value(u"rate").toDouble(-1) >= 0 && c.value(u"fail").toInt() == 0 && c.value(u"unknown").toInt() == 0 &&
            c.value(u"excepted").toInt() == 0)
        {
            ++n;
        }
    }

    return n;
}

QList<FleetHealth::Attention> FleetHealth::attention(const QJsonArray& machines, const QDateTime& now, int limit)
{
    QList<Attention> out;

    for (const QJsonValue& v : machines)
    {
        const QJsonObject m = v.toObject();
        const QString presence = m.value(u"presence").toString();
        const QJsonObject c = m.value(u"compliance").toObject();
        const QString since =
            MachinesModel::relativeTime(QDateTime::fromString(m.value(u"last_seen").toString(), Qt::ISODate), now);

        Attention a
        {
            m.value(u"id").toString(),
            MachinesModel::displayName(m),
            presence,
            {},
            0
        };

        if (presence == u"Offline")
        {
            a.severity = 4;
            a.reason = QStringLiteral("Offline, last seen %1").arg(since.toLower());
        }
        else if (presence == u"Stale")
        {
            a.severity = 3;
            a.reason = QStringLiteral("No report since %1").arg(since.toLower());
        }
        else if (c.value(u"fail").toInt() > 0)
        {
            a.severity = 2;
            a.reason = QStringLiteral("%1 compliance rule(s) failing").arg(c.value(u"fail").toInt());
        }
        else if (c.value(u"unknown").toInt() > 0)
        {
            a.severity = 1;
            a.reason = QStringLiteral("%1 compliance rule(s) unknown").arg(c.value(u"unknown").toInt());
        }

        if (a.severity > 0)
        {
            out << a;
        }
    }

    std::stable_sort(out.begin(), out.end(),
                     [](const Attention& a, const Attention& b)
                     {
                         return a.severity > b.severity;
                     });

    if (out.size() > limit)
    {
        out.resize(limit);
    }

    return out;
}

} // namespace updraft::fleet_ui
