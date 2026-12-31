#include "updraft/fleet_ui/MachineList.h"

#include "updraft/console_core/FleetHealth.h"

#include <algorithm>

namespace updraft::fleet_ui
{

MachineList::MachineList(MachinesModel* machines, QObject* parent)
    : MachineFilterModel(parent)
{
    setSourceModel(machines);
    sort(MachinesModel::Name);

    for (const auto change : { &QAbstractItemModel::rowsInserted, &QAbstractItemModel::rowsRemoved })
    {
        connect(this, change, this, &MachineList::prune);
    }

    connect(this, &QAbstractItemModel::layoutChanged, this, &MachineList::prune);
    connect(this, &QAbstractItemModel::modelReset, this, &MachineList::prune);
}

QHash<int, QByteArray> MachineList::roleNames() const
{
    auto names = MachineFilterModel::roleNames();

    names.insert(ChosenRole, "chosen");
    return names;
}

QVariant MachineList::data(const QModelIndex& index, int role) const
{
    return role == ChosenRole ? m_chosen.contains(MachineFilterModel::data(index, MachinesModel::IdRole).toString())
                              : MachineFilterModel::data(index, role);
}

bool MachineList::filterAcceptsRow(int row, const QModelIndex& parent) const
{
    if (m_attention && FleetHealth::attention({ static_cast<MachinesModel*>(sourceModel())->machineAt(row) },
                                              QDateTime::currentDateTimeUtc(), 1)
                           .isEmpty())
    {
        return false;
    }

    return MachineFilterModel::filterAcceptsRow(row, parent);
}

void MachineList::setAttention(bool only)
{
    m_attention = only;
    invalidate();
}

int MachineList::rowOf(const QString& id) const
{
    const auto* all = static_cast<const MachinesModel*>(sourceModel());

    return mapFromSource(all->index(all->rowOfId(id), 0)).row(); // -1 when it is hidden, or unknown
}

QStringList MachineList::chosen() const
{
    QStringList out;

    for (int i = 0; i < rowCount() && out.size() < m_chosen.size(); ++i)
    {
        if (m_chosen.contains(idAt(i)))
        {
            out << idAt(i);
        }
    }

    return out;
}

void MachineList::put(QSet<QString> ids, const QString& cursor)
{
    if (ids == m_chosen && cursor == m_cursor)
    {
        return;
    }

    m_chosen = std::move(ids);
    m_cursor = cursor;

    if (rowCount() > 0)
    {
        emit dataChanged(index(0, 0), index(rowCount() - 1, 0), { ChosenRole });
    }

    emit chosenChanged();
}

void MachineList::prune()
{
    QSet<QString> stay;

    for (int i = 0; i < rowCount(); ++i)
    {
        if (const QString id = idAt(i); m_chosen.contains(id))
        {
            stay.insert(id);
        }
    }

    put(stay, rowOf(m_cursor) < 0 ? QString() : m_cursor);
    emit countChanged();
}

void MachineList::choose(const QString& id)
{
    if (rowOf(id) < 0)
    {
        return;
    }

    m_anchor = id;
    put({ id }, id);
}

void MachineList::toggle(const QString& id)
{
    if (rowOf(id) < 0)
    {
        return;
    }

    QSet<QString> ids = m_chosen;

    if (!ids.remove(id))
    {
        ids.insert(id);
    }

    m_anchor = id;
    put(ids, id);
}

void MachineList::extendTo(const QString& id)
{
    const int from = rowOf(m_anchor);
    const int to = rowOf(id);

    if (from < 0)
    {
        return choose(id);
    }

    if (to < 0)
    {
        return;
    }

    QSet<QString> ids;

    for (int i = std::min(from, to); i <= std::max(from, to); ++i)
    {
        ids.insert(idAt(i));
    }

    put(ids, id);
}

void MachineList::chooseAll()
{
    QSet<QString> ids;

    for (int i = 0; i < rowCount(); ++i)
    {
        ids.insert(idAt(i));
    }

    put(ids, m_cursor);
}

void MachineList::clear()
{
    put({}, m_cursor);
}

void MachineList::step(int by, bool extend)
{
    if (rowCount() == 0)
    {
        return;
    }

    const int at = rowOf(m_cursor), next = at < 0 ? 0 : std::clamp(at + by, 0, rowCount() - 1);

    extend ? extendTo(idAt(next)) : choose(idAt(next));
}

} // namespace updraft::fleet_ui
