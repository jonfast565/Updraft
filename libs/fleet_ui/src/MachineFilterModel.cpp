#include "updraft/fleet_ui/MachineFilterModel.h"
#include "updraft/fleet_ui/MachinesModel.h"

#include <algorithm>

namespace updraft::fleet_ui {

MachineFilterModel::MachineFilterModel(QObject *parent) : QSortFilterProxyModel(parent)
{
    setSortRole(MachinesModel::SortRole);
    setDynamicSortFilter(true);
}

void MachineFilterModel::setText(const QString &t) { m_text = t.trimmed(); invalidate(); }
void MachineFilterModel::setPresence(const QString &p) { m_presence = p; invalidate(); }
void MachineFilterModel::setGroup(const QString &g) { m_group = g; invalidate(); }
void MachineFilterModel::setTag(const QString &t) { m_tag = t; invalidate(); }
void MachineFilterModel::setValues(QList<Value> all)
{
    if (all == m_values) return;   // the rows would be made anew for nothing
    m_values = std::move(all);
    invalidate();
}
void MachineFilterModel::setMatches(std::optional<QSet<QString>> ids) { m_matches = std::move(ids); invalidate(); }

QStringList MachineFilterModel::activeFilters() const
{
    QStringList out;
    if (!m_presence.isEmpty()) out << QStringLiteral("Status: %1").arg(m_presence);
    if (!m_group.isEmpty()) out << QStringLiteral("Group: %1").arg(m_group);
    if (!m_tag.isEmpty()) out << QStringLiteral("Tag: %1").arg(m_tag);
    return out;
}

bool MachineFilterModel::filterAcceptsRow(int row, const QModelIndex &parent) const
{
    const QAbstractItemModel *m = sourceModel();
    const QModelIndex first = m->index(row, 0, parent);
    if (!m_presence.isEmpty() && first.data(MachinesModel::PresenceRole).toString() != m_presence) return false;
    if (!m_group.isEmpty() && !first.data(MachinesModel::GroupsRole).toStringList().contains(m_group)) return false;
    const QStringList tags = m_tag.isEmpty() && m_values.isEmpty() ? QStringList() : first.data(MachinesModel::TagsRole).toStringList();
    if (!m_tag.isEmpty() && !tags.contains(m_tag)) return false;
    for (const Value &v : m_values)
        if (std::any_of(v.tags.begin(), v.tags.end(), [&](const QString &t) { return tags.contains(t); }) == v.none) return false;
    if (m_matches && !m_matches->contains(first.data(MachinesModel::IdRole).toString())) return false;
    if (m_text.isEmpty()) return true;
    for (int c = 0; c < MachinesModel::ColumnCount; ++c)
        if (m->index(row, c, parent).data().toString().contains(m_text, Qt::CaseInsensitive)) return true;
    return first.data(MachinesModel::NoteRole).toString().contains(m_text, Qt::CaseInsensitive) || first.data(MachinesModel::IdRole).toString().startsWith(m_text, Qt::CaseInsensitive);
}

} // namespace updraft::fleet_ui
