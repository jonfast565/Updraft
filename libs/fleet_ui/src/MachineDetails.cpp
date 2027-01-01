#include "updraft/fleet_ui/MachineDetails.h"

#include "updraft/console_core/ConsoleCore.h"

#include <QQmlEngine>

#include <algorithm>

namespace updraft::fleet_ui
{

MachineDetails::MachineDetails(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_one(core),
      m_transfers(core),
      m_rows({ "text", "line", "tone", "open" })
{
    follow(&m_one);
}

MachineDetails::~MachineDetails() = default;

void MachineDetails::follow(MachineDetail* detail)
{
    connect(detail, &MachineDetail::changed, this, &MachineDetails::changed);
    connect(detail, &MachineDetail::ruleWanted, this, &MachineDetails::ruleWanted);
}

void MachineDetails::show(const QList<QJsonObject>& listed)
{
    const int before = tab();
    const bool were = several();

    m_listed = listed;
    m_tab = before; // the same page, whether one or many are chosen
    m_one.show(listed.size() == 1 ? listed.first() : QJsonObject());

    if (were && listed.size() == 1)
    {
        m_one.setTab(before);
    }

    QStringList ids;

    for (const QJsonObject& machine : listed)
    {
        ids << machine.value(u"id").toString();
    }

    for (const auto& [id, shown] : m_shown)
    {
        if (ids.contains(id))
        {
            shown.detail->show(this->listed(id));
        }
    }

    const auto gone = [&ids](const QString& id)
    {
        return !ids.contains(id);
    };

    m_closed.removeIf(gone);
    m_transfers.onlyMachines(ids);
    m_transfers.setShown(tab() == MachineDetail::Transfers && !ids.isEmpty());
    put();
}

void MachineDetails::put()
{
    QList<QVariantMap> rows;

    for (const QJsonObject& machine : std::as_const(m_listed))
    {
        const QString id = machine.value(u"id").toString();
        const QString presence = machine.value(u"presence").toString();
        const QString platform = machine.value(u"platform").toString();
        rows << QVariantMap
        {
            {
                "key",
                id
            },
            {
                "text",
                MachinesModel::displayName(machine)
            },
            {
                "line",
                platform.isEmpty() ? presence : presence + QStringLiteral(", ") + platform
            },
            {
                "tone",
                int(MachinesModel::presenceTone(presence))
            },
            {
                "open",
                !m_closed.contains(id)
            }
        };
    }

    m_rows.put(rows);
    emit changed();
}

QJsonObject MachineDetails::listed(const QString& machine) const
{
    for (const QJsonObject& one : m_listed)
    {
        if (one.value(u"id").toString() == machine)
        {
            return one;
        }
    }

    return {};
}

MachineDetail* MachineDetails::take(const QString& machine)
{
    if (!several())
    {
        return &m_one;
    }

    Shown& shown = m_shown[machine];

    if (!shown.detail)
    {
        shown.detail = std::make_unique<MachineDetail>(m_core);
        QQmlEngine::setObjectOwnership(shown.detail.get(), QQmlEngine::CppOwnership);
        follow(shown.detail.get());
        shown.detail->setTab(m_tab);
        shown.detail->showSoon(listed(machine)); // not at all when it is only scrolled past
    }

    ++shown.uses;
    return shown.detail.get();
}

void MachineDetails::release(const QString& machine)
{
    const auto it = m_shown.find(machine);

    if (it == m_shown.end() || --it->second.uses > 0)
    {
        return;
    }

    MachineDetail* gone = it->second.detail.release();

    m_shown.erase(it);
    gone->disconnect(this);
    gone->rest();
    gone->setParent(m_core); // never longer than what it asks
    gone->deleteLater();     // its row may still be going away
}

void MachineDetails::again()
{
    if (!m_one.machine().isEmpty())
    {
        m_one.ask();
    }

    for (const auto& [id, shown] : m_shown)
    {
        shown.detail->ask();
    }
}

void MachineDetails::backAgain()
{
    if (!m_one.stale().isEmpty())
    {
        m_one.ask();
    }

    for (const auto& [id, shown] : m_shown)
    {
        if (!shown.detail->stale().isEmpty())
        {
            shown.detail->ask();
        }
    }
}

void MachineDetails::said()
{
    emit m_one.changed();

    for (const auto& [id, shown] : m_shown)
    {
        emit shown.detail->changed();
    }
}

void MachineDetails::setTab(int tab)
{
    m_tab = tab;
    m_one.setTab(tab);

    for (const auto& [id, shown] : m_shown)
    {
        shown.detail->setTab(tab);
    }

    m_transfers.setShown(tab == MachineDetail::Transfers && !m_listed.isEmpty());
    emit changed();
}

bool MachineDetails::any(bool (MachineDetail::*has)() const) const
{
    const auto fits = [has](const auto& shown)
    {
        return (shown.second.detail.get()->*has)();
    };

    return several() ? std::ranges::any_of(m_shown, fits) : (m_one.*has)();
}

QVariantList MachineDetails::tabs() const
{
    const int failing = several() ? 0 : m_one.failing();
    QVariantList out;

    const auto add = [&out](int tab, const QString& text)
    {
        out << QVariantMap
        {
            {
                "tab",
                tab
            },
            {
                "text",
                text
            }
        };
    };

    add(MachineDetail::Summary, tr("Summary"));
    add(MachineDetail::Software, tr("Software"));
    add(MachineDetail::Compliance, failing > 0 ? tr("Compliance (%1)").arg(failing) : tr("Compliance"));

    if (tab() == MachineDetail::Accounts || any(&MachineDetail::hasAccounts))
    {
        add(MachineDetail::Accounts, tr("Accounts"));
    }

    add(MachineDetail::History, tr("History"));
    add(MachineDetail::Transfers, tr("Transfers"));

    if (tab() == MachineDetail::Vms || any(&MachineDetail::hasVms))
    {
        add(MachineDetail::Vms, tr("Virtual machines"));
    }

    return out;
}

bool MachineDetails::allClosed() const
{
    return m_closed.size() == m_listed.size();
}

void MachineDetails::toggle(const QString& machine)
{
    if (m_closed.removeAll(machine) == 0)
    {
        m_closed << machine;
    }

    put();
}

void MachineDetails::toggleAll()
{
    const bool open = allClosed();

    m_closed.clear();

    for (const QJsonObject& machine : std::as_const(m_listed))
    {
        if (!open)
        {
            m_closed << machine.value(u"id").toString();
        }
    }

    put();
}

} // namespace updraft::fleet_ui
