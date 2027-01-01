#include "SettingPlaces.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_ui/MachineSettingsDesk.h"

#include <QJsonArray>
#include <QJsonObject>

#include <algorithm>

namespace updraft::fleet_ui
{

QString SettingPlaces::machines(int n)
{
    return n == 1 ? MachineSettingsDesk::tr("1 machine") : MachineSettingsDesk::tr("%1 machines").arg(n);
}

QString SettingPlaces::nameOf(const Place& p) const
{
    if (p.scope == u"fleet")
    {
        return MachineSettingsDesk::tr("All machines");
    }

    if (p.scope == u"category")
    {
        return m_core->sorting()->isValue(p.name) ? m_core->sorting()->label(p.name) : p.name;
    }

    if (p.scope == u"machines")
    {
        return machines(machinesOf(p));
    }

    return p.scope == u"group" ? MachineSettingsDesk::tr("Group %1").arg(p.name) : m_core->joinDesk()->nameOf(p.name);
}

int SettingPlaces::machinesOf(const Place& p) const
{
    if (const QStringList named = FleetSettings::machinesOf(p); !named.isEmpty())
    {
        return int(named.size());
    }

    if (p.scope == u"category")
    {
        return m_core->sorting()->machines(p.name);
    }

    const QJsonArray all = m_core->client()->machines();

    if (p.scope == u"fleet")
    {
        return int(all.size());
    }

    const auto matches = [&](const QJsonValue& m)
    {
        return m.toObject().value(u"host_groups").toArray().contains(p.name);
    };

    return int(std::ranges::count_if(all, matches));
}

QStringList SettingPlaces::reportedGroups() const
{
    QStringList groups;

    for (const QJsonValue& machine : m_core->client()->machines())
    {
        for (const QJsonValue& group : machine.toObject().value(u"host_groups").toArray())
        {
            groups << group.toString();
        }
    }

    groups.removeDuplicates();
    return groups;
}

} // namespace updraft::fleet_ui
