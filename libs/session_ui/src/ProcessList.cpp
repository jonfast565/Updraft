#include "updraft/session_ui/ProcessList.h"

#include "MachineText.h"
#include "updraft/results/Row.h"
#include "updraft/session_ui/ManageDesk.h"
#include "updraft/session_ui/ManageList.h"

#include <QCollator>
#include <QDateTime>
#include <QLocale>

#include <algorithm>
#include <map>
#include <utility>

namespace updraft::fleet_ui
{

ProcessList::ProcessList(QObject* parent)
    : ManageList(
    {
        { tr("Name"), 22 },
        { tr("CPU %"), 7, true },
        { tr("Memory"), 10, true },
        { tr("User"), 13 },
        { tr("ID"), 8, true },
        { tr("Command"), 60 }
    },
                 1, true, parent)
{}

void ProcessList::clear()
{
    m_last = {};
    ManageList::clear();
}

void ProcessList::put(manage::ViewerSession::Processes all, const std::string& reason)
{
    std::map<std::pair<std::uint64_t, std::uint64_t>, std::uint64_t> before;

    for (const manage::Process& p : m_last.items)
    {
        before[{ p.pid, p.started }] = p.cpuMs;
    }

    const double span = m_last.ms && all.ms > m_last.ms ? double(all.ms - m_last.ms) * all.cores : 0;
    QList<Row> rows;

    for (const manage::Process& p : all.items)
    {
        const auto was = before.find({ p.pid, p.started });
        const bool known = span > 0 && was != before.end() && p.cpuMs >= was->second;
        const double load = known ? std::min(100.0, double(p.cpuMs - was->second) * 100 / span) : -1;
        rows << Row
        {
            key(p),
            {
                MachineText::clean(p.name), known ? QLocale().toString(load, 'f', 1) : QString(),
                QLocale().formattedDataSize(qint64(p.memory), 0, QLocale::DataSizeTraditionalFormat),
                MachineText::clean(p.user), QString::number(p.pid), MachineText::clean(p.command)
            },
            {
                MachineText::clean(p.name), load, double(p.memory), MachineText::clean(p.user), double(p.pid),
                MachineText::clean(p.command)
            },
            1,
            {}
        };
    }

    m_last = std::move(all);
    fill(std::move(rows), reason);
}

std::optional<manage::Process> ProcessList::one() const
{
    const auto matches = [this](const manage::Process& p)
    {
        return key(p) == m_chosen;
    };

    const auto it = std::ranges::find_if(m_last.items, matches);

    return m_chosen.isEmpty() || it == m_last.items.end() ? std::nullopt : std::optional(*it);
}

QString ProcessList::about() const
{
    const auto currentOne = one();

    return currentOne ? MachineText::clean(currentOne->command.empty() ? currentOne->name : currentOne->command)
                      : QString();
}

QString ProcessList::chosenWhyNot() const
{
    const auto currentOne = one();

    return !currentOne ? tr("Choose a process first.")
                       : ManageDesk::reasonText(QString::fromStdString(currentOne->fixed));
}

QVariantList ProcessList::acts() const
{
    return { act("end", tr("End…")), act("kill", tr("Kill…")) };
}

} // namespace updraft::fleet_ui
