#include "updraft/quick_style/PickModel.h"

namespace updraft::quick_style
{

PickModel::PickModel(Check check, QObject* parent)
    : QObject(parent),
      m_check(std::move(check)),
      m_rows({ "text", "ticked" })
{}

QStringList PickModel::words(const QString& typed) const
{
    QStringList out;

    for (const QString& w : typed.simplified().split(u' ', Qt::SkipEmptyParts))
    {
        out << (m_tidy ? m_tidy(w) : w);
    }

    return out;
}

void PickModel::put()
{
    QStringList all = m_known;

    for (const QString& name : m_on)
    {
        if (!all.contains(name))
        {
            all << name;
        }
    }

    QList<QVariantMap> rows;

    for (const QString& name : all)
    {
        rows << QVariantMap
        {
            {
                "key",
                name
            },
            {
                "text",
                m_name ? m_name(name) : name
            },
            {
                "ticked",
                m_on.contains(name)
            }
        };
    }

    m_rows.put(rows);
    emit changed();
}

void PickModel::offer(const QStringList& known)
{
    m_known = known;
    put();
}

void PickModel::choose(const QStringList& names)
{
    m_on = names;
    m_on.removeDuplicates();
    put();
}

QString PickModel::problem(const QString& typed) const
{
    for (const QString& w : words(typed))
    {
        if (const QString why = m_check(w); !why.isEmpty())
        {
            return why;
        }
    }

    return {};
}

bool PickModel::add(const QString& typed)
{
    const QStringList names = words(typed);

    if (names.isEmpty() || !problem(typed).isEmpty())
    {
        return false;
    }

    choose(m_on + names);
    return true;
}

void PickModel::toggle(const QString& name)
{
    if (m_on.removeAll(name) == 0)
    {
        m_on << name;
    }

    put();
}

} // namespace updraft::quick_style
