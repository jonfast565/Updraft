#include "updraft/fleet_ui/MachinePools.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/MachineOrders.h"
#include "updraft/fleet/PoolSettings.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/ui_style/Theme.h"

namespace updraft::fleet_ui
{

using fleet::PoolReport;
using ui_style::Tone;

MachinePools::MachinePools(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_rows({ "name", "line", "standing", "tone", "failed", "goes" })
{}

QString MachinePools::line(const PoolReport& pool)
{
    return tr("%1 waiting · %2 building · at most %3 · %4 done, %5 failed")
        .arg(pool.waiting)
        .arg(pool.working)
        .arg(pool.most)
        .arg(pool.done)
        .arg(pool.failed);
}

QString MachinePools::standing(const PoolReport& pool)
{
    const QString why = QString::fromStdString(PoolReport::stateReason(pool.state));

    return pool.state == "on" ? QString() : why.isEmpty() ? tr("Makes no more VMs") : why; // a newer agent's word
}

QString MachinePools::failure(const PoolReport& pool, const QDateTime& now)
{
    if (pool.last.empty())
    {
        return {};
    }

    const QString what = QString::fromStdString(PoolReport::failureText(pool.last));
    const auto at = QDateTime::fromString(QString::fromStdString(pool.at), Qt::ISODate);

    return tr("Last failure, %1: %2")
        .arg(MachinesModel::relativeTime(at, now).toLower(), what.isEmpty() ? QString::fromStdString(pool.last) : what);
}

void MachinePools::show(const QString& machine, const QJsonObject& facts)
{
    m_machine = machine;

    QList<QVariantMap> rows;

    const QDateTime now = QDateTime::currentDateTimeUtc();
    const QString start = QStringLiteral("vmpool.");
    for (auto it = facts.begin(); it != facts.end(); ++it)
    {
        const QString name = it.key().mid(start.size());
        const auto pool =
            it.key().startsWith(start) ? PoolReport::fromText(it.value().toString().toStdString()) : std::nullopt;

        if (!pool || !fleet::PoolSettings::validName(name.toStdString()))
        {
            continue;
        }

        const bool wrong = pool->state != "on" && pool->state != "paused";
        QVariantMap row;
        row["key"] = name;
        row["name"] = name;
        row["line"] = line(*pool);
        row["standing"] = standing(*pool);
        row["tone"] = int(wrong ? Tone::Danger : Tone::Neutral);
        row["failed"] = failure(*pool, now);
        row["goes"] = pool->state != "paused" && pool->state != "stopped";

        rows << row;
    }

    m_rows.put(rows);
}

void MachinePools::pause(const QString& pool, bool on)
{
    if (m_rows.rowOf(pool) >= 0)
    {
        m_core->orders()->vmOp(m_machine, on ? fleet::VmEntry::Op::PausePool : fleet::VmEntry::Op::ResumePool, { pool },
                               {});
    }
}

} // namespace updraft::fleet_ui
