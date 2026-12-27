#include "updraft/fleet_ui/SelectorModel.h"

#include "updraft/fleet_ui/MachinesModel.h"

#include <algorithm>

namespace updraft::fleet_ui
{

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

struct Kind
{
    const char* key;
    std::vector<std::string> SelectorModel::Part::* list;
};

constexpr Kind kKinds[] =
{
    {
        "group:",
        &SelectorModel::Part::groups
    },
    {
        "tag:",
        &SelectorModel::Part::tags
    },
    {
        "smart:",
        &SelectorModel::Part::smart
    },
    {
        "machine:",
        &SelectorModel::Part::machines
    }
};

}

SelectorModel::SelectorModel(QObject* parent)
    : QObject(parent),
      m_rows({ "group", "text", "ticked" })
{}

// Every value of a category, also one that no machine has yet: a standing assignment can wait for it.
QList<SelectorModel::One> SelectorModel::known(const QJsonArray& machines, const FleetSorting& sorting)
{
    QMap<QString, int> groups, tags;
    QList<One> single;

    for (const QJsonValue& v : machines)
    {
        const QJsonObject m = v.toObject();

        for (const QJsonValue& g : m.value(u"host_groups").toArray())
        {
            ++groups[g.toString()];
        }

        for (const QJsonValue& t : m.value(u"tags").toArray())
        {
            ++tags[t.toString()];
        }

        single << One
        {
            QStringLiteral("machine:") + m.value(u"id").toString(),
            tr("Machines"),
            MachinesModel::displayName(m)
        };
    }

    const auto with = [](const QString& name, int n)
    {
        return tr("%1 (%2)").arg(name).arg(n);
    };

    QList<One> all;

    for (const auto& c : sorting.categories().all())
    {
        for (const auto& value : c.values)
        {
            const QString tag = q(c.id + "." + value.id);
            all << One
            {
                QStringLiteral("tag:") + tag,
                q(c.name),
                with(q(value.name), tags.take(tag))
            };
        }
    }

    for (auto it = groups.cbegin(); it != groups.cend(); ++it)
    {
        all << One
        {
            QStringLiteral("group:") + it.key(),
            tr("Host groups"),
            with(it.key(), it.value())
        };
    }

    for (const auto& g : sorting.groups().all())
    {
        all << One
        {
            QStringLiteral("smart:") + q(g.id),
            tr("Smart groups"),
            q(g.name)
        };
    }

    for (auto it = tags.cbegin(); it != tags.cend(); ++it)
    {
        all << One
        {
            QStringLiteral("tag:") + it.key(),
            tr("Tags"),
            with(it.key(), it.value())
        };
    }

    std::sort(single.begin(), single.end(),
              [](const One& a, const One& b)
              {
                  return a.text.compare(b.text, Qt::CaseInsensitive) < 0;
              });
    return all + single;
}

QStringList SelectorModel::keysOf(const Part& part)
{
    QStringList out;

    for (const Kind& k : kKinds)
    {
        for (const std::string& one : part.*k.list)
        {
            out << QLatin1String(k.key) + q(one);
        }
    }

    return out;
}

void SelectorModel::offer(const QJsonArray& machines, const FleetSorting& sorting)
{
    m_all = known(machines, sorting);
    m_on.removeIf(
        [this](const QString& key)
        {
            return std::none_of(m_all.cbegin(), m_all.cend(),
                                [&](const One& o)
                                {
                                    return o.key == key;
                                });
        });
    put();
}

void SelectorModel::choose(const Part& part)
{
    m_on = keysOf(part);
    m_search.clear();
    put();
}

SelectorModel::Part SelectorModel::part() const
{
    Part p;

    for (const QString& key : m_on)
    {
        for (const Kind& k : kKinds)
        {
            if (key.startsWith(QLatin1String(k.key)))
            {
                (p.*k.list).push_back(key.mid(QLatin1String(k.key).size()).toStdString());
            }
        }
    }

    return p;
}

void SelectorModel::setSearch(const QString& s)
{
    if (s == m_search)
    {
        return;
    }

    m_search = s;
    put();
}

void SelectorModel::toggle(const QString& key)
{
    if (m_on.removeAll(key) == 0)
    {
        m_on << key;
    }

    put();
}

void SelectorModel::put()
{
    const QStringList wanted = m_search.split(u' ', Qt::SkipEmptyParts);
    QList<QVariantMap> rows;

    for (const One& o : m_all)
    {
        const QString all = o.group + u' ' + o.text + u' ' + o.key;
        if (std::all_of(wanted.begin(), wanted.end(),
                        [&](const QString& w)
                        {
                            return all.contains(w, Qt::CaseInsensitive);
                        }))
        {
            rows << QVariantMap
            {
                {
                    "key",
                    o.key
                },
                {
                    "group",
                    o.group
                },
                {
                    "text",
                    o.text
                },
                {
                    "ticked",
                    m_on.contains(o.key)
                }
            };
        }
    }

    m_rows.put(rows);
    emit changed();
}

QString SelectorModel::words(const QStringList& names)
{
    constexpr qsizetype kMost = 6;
    const QString shown = names.mid(0, kMost).join(QStringLiteral(", "));
    return names.size() > kMost ? tr("%1 and %2 more").arg(shown).arg(names.size() - kMost) : shown;
}

QString SelectorModel::text() const
{
    QStringList names;

    for (const One& o : m_all)
    {
        if (m_on.contains(o.key))
        {
            names << o.text;
        }
    }

    return words(names);
}

QString SelectorModel::said(const Part& part, const QJsonArray& machines, const FleetSorting& sorting)
{
    if (part.all)
    {
        return tr("All machines");
    }

    QStringList names;

    for (const std::string& g : part.groups)
    {
        names << tr("Host group %1").arg(q(g));
    }

    for (const std::string& t : part.tags)
    {
        names << (sorting.isValue(q(t)) ? sorting.label(q(t)) : tr("Tag %1").arg(q(t)));
    }

    for (const std::string& s : part.smart)
    {
        const auto* g = sorting.groups().find(s);
        names << (g ? q(g->name) : q(s));
    }

    for (const std::string& m : part.machines)
    {
        const auto it = std::find_if(machines.begin(), machines.end(),
                                     [id = q(m)](const QJsonValue& one)
                                     {
                                         return one[u"id"].toString() == id;
                                     });
        names << (it == machines.end() ? q(m).left(12) : MachinesModel::displayName((*it).toObject()));
    }

    return words(names);
}

} // namespace updraft::fleet_ui
