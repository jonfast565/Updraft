// +--------------------------------------------------------------------------------------------------+
// | File:        Records.h                                                                           |
// | Description: The entries of a list that is being filled in, one of them chosen, and the list as  |
// |              it was before something was taken away.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <optional>
#include <QList>
#include <utility>
#include <QtQml/qqmlregistration.h>
#include <algorithm>
#include <tuple>

namespace updraft::fleet_ui
{

// The entries of a list that is being filled in, one of them chosen, and the list as it was before something was taken
// away.
template <class Entry>
class Records
{
public:
    struct Item
    {
        int id;
        Entry entry;
    };

    const QList<Item>& items() const { return m_items; }

    int count() const { return int(m_items.size()); }

    int at() const { return indexOf(m_chosen); } // the chosen one's place, -1 when the list is empty

    int chosen() const { return m_chosen; }

    void choose(int id)
    {
        if (indexOf(id) >= 0)
        {
            m_chosen = id;
        }
    }

    Entry* find(int id)
    {
        const int i = indexOf(id);

        return i < 0 ? nullptr : &m_items[i].entry;
    }

    Entry* current() { return find(m_chosen); }

    const Entry* current() const
    {
        const int i = at();

        return i < 0 ? nullptr : &m_items[i].entry;
    }

    void add(Entry e) // after the chosen one, and chosen
    {
        m_items.insert(at() + 1, { m_next, std::move(e) });
        m_chosen = m_next++;
    }

    void put(const QList<Entry>& all)
    {
        m_items.clear();

        for (const Entry& e : all)
        {
            m_items.append({ m_next++, e });
        }

        m_chosen = m_items.isEmpty() ? 0 : m_items.first().id;
    }

    void remove()
    {
        const int i = at();

        if (i < 0)
        {
            return;
        }

        m_items.removeAt(i);
        m_chosen = m_items.isEmpty() ? 0 : m_items[std::min(i, count() - 1)].id;
    }

    void keep() { m_before = { m_items, m_chosen }; }

    void restore()
    {
        if (!m_before)
        {
            return;
        }

        std::tie(m_items, m_chosen) = *m_before;
        m_before.reset();
    }

private:
    int indexOf(int id) const
    {
        for (int i = 0; i < m_items.size(); ++i)
        {
            if (m_items[i].id == id)
            {
                return i;
            }
        }

        return -1;
    }

    QList<Item> m_items;
    int m_chosen = 0;
    int m_next = 1;
    std::optional<std::pair<QList<Item>, int>> m_before;
};

} // namespace updraft::fleet_ui
