#include "updraft/console_core/FleetHealth.h"

#include "updraft/fleet_forms/MachinesModel.h"

#include <QJsonObject>

#include <algorithm>

namespace updraft::fleet_ui
{

int FleetHealth::compliantMachines(const QJsonArray& machines)
{
    int n = 0;

    for (const QJsonValue& v : machines)
    {
        const QJsonObject object = v.toObject().value(u"compliance").toObject();
        if (object.value(u"rate").toDouble(-1) >= 0 && object.value(u"fail").toInt() == 0 &&
            object.value(u"unknown").toInt() == 0 && object.value(u"excepted").toInt() == 0)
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
        const QJsonObject object = v.toObject();
        const QString presence = object.value(u"presence").toString();
        const QJsonObject value = object.value(u"compliance").toObject();
        const QString since =
            MachinesModel::relativeTime(QDateTime::fromString(object.value(u"last_seen").toString(), Qt::ISODate), now);

        Attention attention
        {
            object.value(u"id").toString(),
            MachinesModel::displayName(object),
            presence,
            {},
            0
        };

        if (presence == u"Offline")
        {
            attention.severity = 4;
            attention.reason = QStringLiteral("Offline, last seen %1").arg(since.toLower());
        }
        else if (presence == u"Stale")
        {
            attention.severity = 3;
            attention.reason = QStringLiteral("No report since %1").arg(since.toLower());
        }
        else if (value.value(u"fail").toInt() > 0)
        {
            attention.severity = 2;
            attention.reason = QStringLiteral("%1 compliance rule(s) failing").arg(value.value(u"fail").toInt());
        }
        else if (value.value(u"unknown").toInt() > 0)
        {
            attention.severity = 1;
            attention.reason = QStringLiteral("%1 compliance rule(s) unknown").arg(value.value(u"unknown").toInt());
        }

        if (attention.severity > 0)
        {
            out << attention;
        }
    }

    const auto bySeverity = [](const Attention& a, const Attention& b)
    {
        return a.severity > b.severity;
    };

    std::ranges::stable_sort(out, bySeverity);

    if (out.size() > limit)
    {
        out.resize(limit);
    }

    return out;
}

} // namespace updraft::fleet_ui
