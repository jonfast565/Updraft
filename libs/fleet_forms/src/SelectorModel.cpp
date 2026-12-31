#include "updraft/fleet_forms/SelectorModel.h"

#include "SelectorModelKind.h"
#include "updraft/fleet_forms/MachinesModel.h"

#include <QJsonValue>
#include <QList>

#include <algorithm>

namespace updraft::fleet_ui
{

namespace
{

constexpr SelectorModelKind kKinds[] =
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

QString SelectorModel::q(const std::string& s)
{
    return QString::fromStdString(s);
}

SelectorModel::SelectorModel(QObject* parent)
    : QObject(parent),
      m_rows({ "group", "text", "ticked" })
{}

QList<SelectorModel::One> SelectorModel::known(const QJsonArray& machines, const FleetSorting& sorting)
{
    QMap<QString, int> groups;
    QMap<QString, int> tags;

    for (const QJsonValue& value : machines)
    {
        const QJsonObject machine = value.toObject();

        for (const QJsonValue& group : machine.value(u"host_groups").toArray())
        {
            ++groups[group.toString()];
        }

        for (const QJsonValue& tag : machine.value(u"tags").toArray())
        {
            ++tags[tag.toString()];
        }
    }

    QList<One> all = ofCategories(sorting, &tags);

    all << ofCounts(QStringLiteral("group:"), tr("Host groups"), groups);

    for (const auto& smart : sorting.groups().all())
    {
        all << One
        {
            QStringLiteral("smart:") + q(smart.id),
            tr("Smart groups"),
            q(smart.name)
        };
    }

    all << ofCounts(QStringLiteral("tag:"), tr("Tags"), tags);
    return all + ofMachines(machines);
}

QString SelectorModel::counted(const QString& name, int count)
{
    return tr("%1 (%2)").arg(name).arg(count);
}

// Every value of a category, also one that no machine has yet: a standing assignment can wait for it.
QList<SelectorModel::One> SelectorModel::ofCategories(const FleetSorting& sorting, QMap<QString, int>* tags)
{
    QList<One> all;

    for (const auto& category : sorting.categories().all())
    {
        for (const auto& value : category.values)
        {
            const QString tag = q(category.id + "." + value.id);
            all << One
            {
                QStringLiteral("tag:") + tag,
                q(category.name),
                counted(q(value.name), tags->take(tag))
            };
        }
    }

    return all;
}

QList<SelectorModel::One> SelectorModel::ofCounts(const QString& prefix, const QString& group,
                                                  const QMap<QString, int>& counts)
{
    QList<One> all;

    for (auto it = counts.cbegin(); it != counts.cend(); ++it)
    {
        all << One
        {
            prefix + it.key(),
            group,
            counted(it.key(), it.value())
        };
    }

    return all;
}

QList<SelectorModel::One> SelectorModel::ofMachines(const QJsonArray& machines)
{
    QList<One> all;

    for (const QJsonValue& value : machines)
    {
        const QJsonObject machine = value.toObject();
        all << One
        {
            QStringLiteral("machine:") + machine.value(u"id").toString(),
            tr("Machines"),
            MachinesModel::displayName(machine)
        };
    }

    const auto isBefore = [](const One& a, const One& b)
    {
        return a.text.compare(b.text, Qt::CaseInsensitive) < 0;
    };

    std::ranges::sort(all, isBefore);
    return all;
}

QStringList SelectorModel::keysOf(const Part& part)
{
    QStringList out;

    for (const SelectorModelKind& k : kKinds)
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

    const auto isGone = [this](const QString& key)
    {
        const auto hasKey = [&](const One& o)
        {
            return o.key == key;
        };

        return std::none_of(m_all.cbegin(), m_all.cend(), hasKey);
    };

    m_on.removeIf(isGone);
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
    Part part;

    for (const QString& key : m_on)
    {
        const auto isOfKind = [&key](const SelectorModelKind& kind)
        {
            return key.startsWith(QLatin1String(kind.key));
        };

        const auto kind = std::ranges::find_if(kKinds, isOfKind);
        if (kind != std::end(kKinds))
        {
            (part.*kind->list).push_back(key.mid(QLatin1String(kind->key).size()).toStdString());
        }
    }

    return part;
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

        const auto matches = [&](const QString& w)
        {
            return all.contains(w, Qt::CaseInsensitive);
        };

        if (!std::ranges::all_of(wanted, matches))
        {
            continue;
        }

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
        const auto* found = sorting.groups().find(s);

        names << (found ? q(found->name) : q(s));
    }

    for (const std::string& m : part.machines)
    {
        auto matches = [id = q(m)](const QJsonValue& one)
        {
            return one[u"id"].toString() == id;
        };

        const auto it = std::ranges::find_if(machines, std::move(matches));

        names << (it == machines.end() ? q(m).left(12) : MachinesModel::displayName((*it).toObject()));
    }

    return words(names);
}

} // namespace updraft::fleet_ui
