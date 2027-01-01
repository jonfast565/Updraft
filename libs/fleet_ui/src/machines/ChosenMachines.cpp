#include "ChosenMachines.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/ServerCalls.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_ui/MachinesDesk.h"
#include "updraft/session_ui/MachineLimits.h"

#include <algorithm>

namespace updraft::fleet_ui
{

QStringList ChosenMachines::ids() const
{
    return m_list.chosen();
}

QJsonObject ChosenMachines::machine(const QString& id) const
{
    return m_machines.machineAt(m_machines.rowOfId(id));
}

QStringList ChosenMachines::names(const QStringList& ids) const
{
    QStringList out;

    for (const QString& id : ids)
    {
        out << MachinesModel::displayName(machine(id));
    }

    return out;
}

QString ChosenMachines::text() const
{
    return count() == 1 ? names(ids()).first() : MachinesDesk::tr("%1 machines").arg(count());
}

QVariantList ChosenMachines::byPresence() const
{
    QVariantList out;

    const QStringList chosen = ids();
    for (const char* presence : { "Online", "Stale", "Offline" })
    {
        const auto matches = [&](const QString& id)
        {
            return machine(id).value(u"presence").toString() == QLatin1String(presence);
        };

        const auto result = std::ranges::count_if(chosen, matches);
        if (result > 0)
        {
            out << QVariantMap
            {
                {
                    "status",
                    QLatin1String(presence)
                },
                {
                    "tone",
                    int(MachinesModel::presenceTone(QLatin1String(presence)))
                },
                {
                    "machines",
                    int(result)
                }
            };
        }
    }

    return out;
}

QStringList ChosenMachines::sleepers() const
{
    QStringList out;

    for (const QString& id : ids())
    {
        if (machine(id).value(u"presence").toString() != u"Online")
        {
            out << id;
        }
    }

    return out;
}

QString ChosenMachines::whyNotOpen(fleet::CommandAction a) const
{
    const QStringList chosen = ids();

    if (!m_desk.whyNot().isEmpty())
    {
        return m_desk.whyNot();
    }

    if (chosen.size() > kMostSessions)
    {
        return MachinesDesk::tr("For up to %1 machines at a time.").arg(kMostSessions);
    }

    for (const QString& id : chosen)
    {
        if (const QString why = MachineLimits::why(machine(id), a); !why.isEmpty())
        {
            return chosen.size() == 1 ? why : MachinesDesk::tr("%1: %2").arg(names({ id }).first(), why);
        }
    }

    return {};
}

void ChosenMachines::open(fleet::CommandAction a) const
{
    if (!whyNotOpen(a).isEmpty())
    {
        return;
    }

    for (const QString& id : ids())
    {
        m_core->openSession(a, id, names({ id }).first());
    }
}

QString ChosenMachines::whyNotForget() const
{
    if (const QString why = m_core->calls()->whyNotForget(); !why.isEmpty())
    {
        return why;
    }

    const QStringList chosen = ids();

    const auto matches = [this](const QString& id)
    {
        return machine(id).value(u"presence").toString() == u"Offline";
    };

    const bool gone = std::ranges::all_of(chosen, matches);

    return gone ? QString() : MachinesDesk::tr("Only for machines that are offline.");
}

QString ChosenMachines::wakeText() const
{
    const int n = int(sleepers().size());

    return (n == 0 || n == count() ? MachinesDesk::tr("Wake") : MachinesDesk::tr("Wake %1 of %2").arg(n).arg(count())) +
           (n > 1 ? QStringLiteral("…") : QString());
}

} // namespace updraft::fleet_ui
