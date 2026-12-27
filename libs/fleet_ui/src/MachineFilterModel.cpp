#include "updraft/fleet_ui/MachineFilterModel.h"
#include "updraft/fleet_ui/MachinesModel.h"

#include <algorithm>

namespace updraft::fleet_ui
{

MachineFilterModel::MachineFilterModel(QObject* parent)
    : QSortFilterProxyModel(parent)
{
    setSortRole(MachinesModel::SortRole);
    setDynamicSortFilter(true);
}

void MachineFilterModel::setText(const QString& t)
{
    m_text = t.trimmed().toLower();
    invalidate();
}

void MachineFilterModel::setPresence(const QString& p)
{
    m_presence = p;
    invalidate();
}

void MachineFilterModel::setGroup(const QString& g)
{
    m_group = g;
    invalidate();
}

void MachineFilterModel::setTag(const QString& t)
{
    m_tag = t;
    invalidate();
}

void MachineFilterModel::setValues(QList<Value> all)
{
    if (all == m_values)
    {
        return; // the rows would be made anew for nothing
    }

    m_values = std::move(all);
    invalidate();
}

void MachineFilterModel::setMatches(std::optional<QSet<QString>> ids)
{
    m_matches = std::move(ids);
    invalidate();
}

bool MachineFilterModel::filterAcceptsRow(int row, const QModelIndex& parent) const
{
    const QAbstractItemModel* m = sourceModel();
    const QModelIndex first = m->index(row, 0, parent);

    if (!m_presence.isEmpty() && first.data(MachinesModel::PresenceRole).toString() != m_presence)
    {
        return false;
    }

    if (!m_group.isEmpty() && !first.data(MachinesModel::GroupsRole).toStringList().contains(m_group))
    {
        return false;
    }

    const QStringList tags =
        m_tag.isEmpty() && m_values.isEmpty() ? QStringList() : first.data(MachinesModel::TagsRole).toStringList();

    if (!m_tag.isEmpty() && !tags.contains(m_tag))
    {
        return false;
    }

    for (const Value& v : m_values)
    {
        if (std::any_of(v.tags.begin(), v.tags.end(),
                        [&](const QString& t)
                        {
                            return tags.contains(t);
                        }) == v.none)
        {
            return false;
        }
    }

    if (m_matches && !m_matches->contains(first.data(MachinesModel::IdRole).toString()))
    {
        return false;
    }

    if (m_text.isEmpty())
    {
        return true;
    }

    const QString all = static_cast<const MachinesModel*>(m)->searched(row),
                  id = first.data(MachinesModel::IdRole).toString(),
                  seen = first.data(MachinesModel::LastSeenText).toString();
    const QStringList words = m_text.split(u' ', Qt::SkipEmptyParts); // each somewhere, as in "Send to"
    return std::all_of(words.begin(), words.end(),
                       [&](const QString& w)
                       {
                           return all.contains(w) || id.startsWith(w) || seen.contains(w, Qt::CaseInsensitive);
                       });
}

} // namespace updraft::fleet_ui
