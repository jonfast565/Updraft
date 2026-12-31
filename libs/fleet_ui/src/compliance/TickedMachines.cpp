#include "TickedMachines.h"

#include "updraft/fleet_ui/ComplianceDesk.h"

#include <QClipboard>
#include <QFile>
#include <QFileDialog>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QPointer>

namespace updraft::fleet_ui
{

TickedMachines::TickedMachines()
    : m_rows({ "text", "line", "end", "ticked" })
{}

void TickedMachines::put(const QJsonArray& machines, const More& more)
{
    QList<QVariantMap> rows;
    QSet<QString> there;

    for (const QJsonValue& v : machines)
    {
        const QJsonObject object = v.toObject();
        const QString id = object.value(u"machine").toString();
        const QString label = object.value(u"label").toString();

        there << id;

        QVariantMap row
        {
            {
                "key",
                id
            },
            {
                "text",
                label.isEmpty() ? ComplianceDesk::tr("Machine %1").arg(id.left(8)) : label
            },
            {
                "ticked",
                m_ticked.contains(id)
            }
        };

        row.insert(more(object));
        rows << row;
    }

    m_ticked.intersect(there); // who is gone is not chosen any more
    m_rows.put(rows);
}

void TickedMachines::tick(const QString& machine)
{
    if (!m_ticked.remove(machine))
    {
        m_ticked << machine;
    }
}

QStringList TickedMachines::all() const
{
    QStringList out;

    for (const QVariantMap& r : m_rows.rows())
    {
        out << r.value("key").toString();
    }

    return out;
}

QStringList TickedMachines::ticked() const
{
    QStringList out = all();

    const auto isGone = [this](const QString& id)
    {
        return !m_ticked.contains(id);
    };

    out.removeIf(isGone);
    return out;
}

} // namespace updraft::fleet_ui
