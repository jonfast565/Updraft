#include "updraft/session_ui/ServiceList.h"

#include "MachineText.h"
#include "updraft/results/Row.h"
#include "updraft/session_ui/ManageDesk.h"
#include "updraft/session_ui/ManageList.h"

#include <QCollator>
#include <QDateTime>
#include <QLocale>

#include <map>
#include <utility>

namespace updraft::fleet_ui
{

using manage::AtStart;
using manage::ServiceState;

ServiceList::ServiceList(QObject* parent)
    : ManageList({ { tr("Name"), 30 }, { tr("State"), 10 }, { tr("At start"), 9 }, { tr("Description"), 46 } }, 0,
                 false, parent)
{}

void ServiceList::clear()
{
    m_services.clear();
    ManageList::clear();
}

void ServiceList::put(std::vector<manage::Service> all, const std::string& reason)
{
    m_services = std::move(all);

    QList<Row> rows;

    for (const manage::Service& s : m_services)
    {
        rows << rowOf(s);
    }

    fill(std::move(rows), reason);
}

ServiceList::Row ServiceList::rowOf(const manage::Service& s)
{
    struct Said
    {
        QString text;
        int tone;
    };

    static const std::map<ServiceState, Said> kStates
    {
        {
            ServiceState::Unknown,
            { tr("Unknown"), 1 }
        },
        {
            ServiceState::Running,
            { tr("Running"), 3 }
        },
        {
            ServiceState::Stopped,
            { tr("Stopped"), 1 }
        },
        {
            ServiceState::Failed,
            { tr("Failed"), 5 }
        },
        {
            ServiceState::Busy,
            { tr("Changing"), 2 }
        },
        {
            ServiceState::Finished,
            { tr("Done"), 1 }
        }
    };

    const Said& state = kStates.at(s.state);
    Row row
    {
        QString::fromStdString(s.name),
        { MachineText::clean(s.name), state.text, startText(s.atStart), MachineText::clean(s.title) },
        {},
        state.tone,
        {}
    };

    for (const QString& c : std::as_const(row.cells))
    {
        row.sorted << c;
    }

    return row;
}

QString ServiceList::startText(AtStart start)
{
    static const std::map<AtStart, QString> kStarts
    {
        {
            AtStart::Unknown,
            tr("Unknown")
        },
        {
            AtStart::On,
            tr("On")
        },
        {
            AtStart::Off,
            tr("Off")
        },
        {
            AtStart::Fixed,
            tr("Fixed")
        }
    };

    return kStarts.at(start);
}

std::optional<manage::Service> ServiceList::one() const
{
    const auto matches = [this](const manage::Service& s)
    {
        return QString::fromStdString(s.name) == m_chosen;
    };

    const auto it = std::ranges::find_if(m_services, matches);

    return m_chosen.isEmpty() || it == m_services.end() ? std::nullopt : std::optional(*it);
}

QString ServiceList::about() const
{
    const auto currentOne = one();

    if (!currentOne)
    {
        return {};
    }

    return MachineText::clean(currentOne->name) +
           (currentOne->title.empty() ? QString() : QStringLiteral("\n") + MachineText::clean(currentOne->title)) +
           (currentOne->pid ? QStringLiteral("\n") + tr("Process %1").arg(currentOne->pid) : QString());
}

QString ServiceList::chosenWhyNot() const
{
    const auto currentOne = one();

    return !currentOne ? tr("Choose a service first.")
                       : ManageDesk::reasonText(QString::fromStdString(currentOne->fixed));
}

QVariantList ServiceList::acts() const
{
    const auto currentOne = one();
    const bool up =
        currentOne && (currentOne->state == ServiceState::Running || currentOne->state == ServiceState::Busy);
    const bool on = currentOne && currentOne->atStart == AtStart::On;
    const QString fixed = currentOne && currentOne->atStart == AtStart::Fixed
                              ? ManageDesk::reasonText(QStringLiteral("start-fixed"))
                              : QString();
    return
    {
        act("start", tr("Start"), up ? tr("It runs already.") : QString()),
        act("stop", tr("Stop…"), up ? QString() : tr("It does not run.")),
        act("restart", tr("Restart…"), up ? QString() : tr("It does not run.")),
        on ? act("disable", tr("Don't start with the system…"), fixed)
           : act("enable", tr("Start with the system"), fixed),
        peoplesAct()
    };
}

// A setting of the machine, not something this session does: it goes by the right to change settings.
QVariantMap ServiceList::peoplesAct() const
{
    const bool listed = !m_chosen.isEmpty() && m_peoples.contains(m_chosen);
    const QString own = listed ? QString() : chosenWhyNot();
    return
    {
        { "op", listed ? "unlet" : "let" },
        { "text", listed ? tr("Don't let people restart it…") : tr("Let people restart it…") },
        { "why", own.isEmpty() ? m_whyNotPeoples : own }
    };
}

void ServiceList::setPeoples(const QStringList& names, const QString& whyNot)
{
    m_peoples = names;
    m_whyNotPeoples = whyNot;
    emit changed();
}

} // namespace updraft::fleet_ui
