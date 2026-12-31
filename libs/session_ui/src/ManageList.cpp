#include "updraft/session_ui/ManageList.h"

#include "updraft/results/Row.h"
#include "updraft/session_ui/ManageDesk.h"

#include <QCollator>
#include <QDateTime>
#include <QLocale>
#include <QVariant>

#include <utility>

namespace updraft::fleet_ui
{

ManageList::ManageList(QList<Column> columns, int sort, bool down, QObject* parent)
    : QObject(parent),
      m_columns(std::move(columns)),
      m_rows({ "cells", "tone" }),
      m_sort(sort),
      m_down(down)
{}

QVariantList ManageList::columns() const
{
    QVariantList out;

    for (const Column& c : m_columns)
    {
        out << QVariantMap
        {
            {
                "text",
                c.text
            },
            {
                "chars",
                c.chars
            }
        };
    }

    return out;
}

void ManageList::setSearch(const QString& text)
{
    if (std::exchange(m_search, text) != text)
    {
        show();
    }
}

void ManageList::sortBy(int column)
{
    m_down = column == m_sort ? !m_down : m_columns.value(column).number; // of numbers the largest matter
    m_sort = column;
    show();
}

void ManageList::choose(const QString& key)
{
    m_chosen = key;
    emit changed();
}

void ManageList::setDoing(const QString& whyNot)
{
    m_whyNot = whyNot;
    emit changed();
}

QVariantMap ManageList::act(const char* op, const QString& text, const QString& whyNot) const
{
    const QString own = chosenWhyNot();
    return
    {
        { "op", op },
        { "text", text },
        {
            "why", !m_whyNot.isEmpty() ? m_whyNot
                   : !own.isEmpty()    ? own
                                       : whyNot
        }
    };
}

ManageList::State ManageList::state() const
{
    if (!m_loaded)
    {
        return Loading;
    }

    if (m_all.isEmpty())
    {
        return m_failed ? Failed : Empty;
    }

    return m_rows.count() == 0 ? NoMatch : Filled;
}

void ManageList::fill(QList<Row> rows, const std::string& reason)
{
    m_loaded = true;
    m_failed = !reason.empty();
    m_note = ManageDesk::reasonText(QString::fromStdString(reason));
    m_all = std::move(rows);

    const auto hasKey = [this](const Row& r)
    {
        return r.key == m_chosen;
    };

    if (std::ranges::none_of(m_all, hasKey))
    {
        m_chosen.clear();
    }

    show();
}

void ManageList::clear()
{
    fill({}, {});
    m_loaded = false;
    setSearch({});
    emit changed();
}

void ManageList::show()
{
    QList<const Row*> some;

    const QString want = m_search.trimmed();
    for (const Row& r : m_all)
    {
        if (want.isEmpty() || r.also.contains(want, Qt::CaseInsensitive) ||
            r.cells.join(u'\n').contains(want, Qt::CaseInsensitive))
        {
            some << &r;
        }
    }

    QCollator words;

    words.setNumericMode(true);
    words.setCaseSensitivity(Qt::CaseInsensitive);

    const auto isBefore = [&](const Row* a, const Row* b)
    {
        const QVariant value = a->sorted.value(m_sort);
        const QVariant object = b->sorted.value(m_sort);
        const bool number = m_columns.value(m_sort).number;
        const int order = !number                                ? words.compare(value.toString(), object.toString())
                          : value.toDouble() < object.toDouble() ? -1
                                                                 : value.toDouble() > object.toDouble();

        return order != 0 ? (m_down ? order > 0 : order < 0) : words.compare(a->cells.value(0), b->cells.value(0)) < 0;
    };

    std::ranges::stable_sort(some, isBefore);

    QList<QVariantMap> rows;

    for (const Row* r : some)
    {
        rows << QVariantMap
        {
            {
                "key",
                r->key
            },
            {
                "cells",
                r->cells
            },
            {
                "tone",
                r->tone
            }
        };
    }

    m_rows.put(rows);
    emit changed();
}

} // namespace updraft::fleet_ui
