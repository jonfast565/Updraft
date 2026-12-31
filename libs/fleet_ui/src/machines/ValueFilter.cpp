#include "ValueFilter.h"

#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_ui/MachinesDesk.h"

#include <algorithm>

namespace updraft::fleet_ui
{

namespace
{

const QString kNotSet = QStringLiteral("-");

}

QVariantList ValueFilter::categories() const
{
    QVariantList out;

    for (const auto& c : m_sorting->categories().all())
    {
        if (c.values.empty())
        {
            continue;
        }

        QVariantList values
        {
            QVariantMap{ { "tag", QString() }, { "text", MachinesDesk::tr("Any") } },
            QVariantMap{ { "tag", kNotSet }, { "text", MachinesDesk::tr("Not set") } }
        };

        for (const auto& v : c.values)
        {
            values << QVariantMap
            {
                {
                    "tag",
                    QString::fromStdString(c.tag(v))
                },
                {
                    "text",
                    QString::fromStdString(v.name)
                }
            };
        }

        out << QVariantMap
        {
            {
                "id",
                QString::fromStdString(c.id)
            },
            {
                "name",
                QString::fromStdString(c.name)
            },
            {
                "values",
                values
            }
        };
    }

    return out;
}

bool ValueFilter::set(const QString& category, const QString& tag)
{
    if (m_values.value(category).toString() == tag)
    {
        return false;
    }

    if (tag.isEmpty())
    {
        m_values.remove(category);
    }
    else
    {
        m_values.insert(category, tag);
    }

    apply();
    return true;
}

void ValueFilter::dropGone()
{
    const auto& all = m_sorting->categories().all();
    for (const QString& id : m_values.keys())
    {
        const auto matches = [&](const auto& category)
        {
            return category.id == id.toStdString() && !category.values.empty();
        };

        if (std::ranges::none_of(all, matches))
        {
            m_values.remove(id);
        }
    }
}

QStringList ValueFilter::tagsOf(const QString& id) const
{
    QStringList tags;

    for (const auto& category : m_sorting->categories().all())
    {
        if (category.id != id.toStdString())
        {
            continue;
        }

        for (const auto& value : category.values)
        {
            tags << QString::fromStdString(category.tag(value));
        }
    }

    return tags;
}

void ValueFilter::apply()
{
    QList<MachineFilterModel::Value> all;

    for (auto it = m_values.cbegin(); it != m_values.cend(); ++it)
    {
        MachineFilterModel::Value value
        {
            { it.value().toString() },
            it.value().toString() == kNotSet
        };

        if (value.none)
        {
            value.tags = tagsOf(it.key());
        }

        all << value;
    }

    m_list->setValues(all);
}

QVariantList ValueFilter::smartGroups() const
{
    QVariantList out;

    for (const auto& g : m_sorting->groups().all())
    {
        out << QVariantMap
        {
            {
                "id",
                QString::fromStdString(g.id)
            },
            {
                "name",
                QString::fromStdString(g.name)
            }
        };
    }

    return out;
}

QString ValueFilter::text(const QString& category) const
{
    const QString tag = m_values.value(category).toString();
    if (tag != kNotSet)
    {
        return m_sorting->label(tag);
    }

    const auto* owner = m_sorting->categories().owner((category + QStringLiteral(".x")).toStdString());

    return MachinesDesk::tr("%1: Not set").arg(owner ? QString::fromStdString(owner->name) : category);
}

} // namespace updraft::fleet_ui
