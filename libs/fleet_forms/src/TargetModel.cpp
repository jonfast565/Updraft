#include "updraft/fleet_forms/TargetModel.h"

#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/qt_convert/QtText.h"

#include <algorithm>

namespace updraft::fleet_ui
{

TargetModel::TargetModel(QObject* parent)
    : QObject(parent),
      m_rows({ "text", "line", "ticked" }),
      m_groups(
          [](const QString&)
          {
              return QString();
          })
{
    connect(&m_groups, &PickModel::changed, this, &TargetModel::changed);
}

void TargetModel::setMachines(const QJsonArray& machines)
{
    m_all = machines;

    QStringList there;

    for (const QJsonValue& m : machines)
    {
        there << m[u"id"].toString();
    }

    const auto isGone = [&](const QString& id)
    {
        return !there.contains(id);
    };

    m_on.removeIf(isGone);
    m_groups.offer(PushPlanner::groups(machines));
    put();
}

// A machine or group that is no longer known is left out: never does the choice become wider than it was.
void TargetModel::choose(const PushTarget& t)
{
    m_kind = t.all ? Everyone : !t.groups.empty() ? Groups : t.machines.empty() ? Nobody : Chosen;
    m_search.clear();
    m_onlyTicked = false;
    m_on.clear();

    QStringList groups = QtText::fromStd(t.groups);

    auto isUnknown = [known = PushPlanner::groups(m_all)](const QString& g)
    {
        return !known.contains(g);
    };

    groups.removeIf(std::move(isUnknown));
    m_groups.choose(groups);

    for (const QJsonValue& m : m_all)
    {
        if (std::ranges::find(t.machines, m[u"id"].toString().toStdString()) != t.machines.end())
        {
            m_on << m[u"id"].toString();
        }
    }

    put();
}

PushTarget TargetModel::target() const
{
    PushTarget target;
    target.all = m_kind == Everyone;

    if (m_kind == Groups)
    {
        target.groups = QtText::toStd(m_groups.chosen());
    }

    if (m_kind == Chosen)
    {
        target.machines = QtText::toStd(m_on);
    }

    return target;
}

void TargetModel::setKind(int kind)
{
    if (kind == m_kind || kind < Nobody || kind > Everyone)
    {
        return;
    }

    m_kind = Kind(kind);
    emit changed();
}

void TargetModel::setSearch(const QString& s)
{
    if (s == m_search)
    {
        return;
    }

    m_search = s;
    put();
}

void TargetModel::setOnlyTicked(bool on)
{
    m_onlyTicked = on;
    put();
}

bool TargetModel::shows(const QJsonObject& m) const
{
    if (m_onlyTicked && !m_on.contains(m.value(u"id").toString()))
    {
        return false;
    }

    QStringList text
    {
        MachinesModel::displayName(m), m.value(u"platform").toString(), m.value(u"id").toString(),
        m.value(u"presence").toString()
    };

    for (const char16_t* list : { u"host_groups", u"tags" })
    {
        for (const QJsonValue& g : m.value(list).toArray())
        {
            text << g.toString();
        }
    }

    const QString all = text.join(u' ');
    const QStringList words = m_search.split(u' ', Qt::SkipEmptyParts);

    const auto matches = [&](const QString& w)
    {
        return all.contains(w, Qt::CaseInsensitive);
    };

    return std::ranges::all_of(words, matches);
}

void TargetModel::put()
{
    QList<QVariantMap> rows;

    for (const QJsonValue& v : m_all)
    {
        const QJsonObject object = v.toObject();
        const QString id = object.value(u"id").toString();
        const QString presence = object.value(u"presence").toString();

        if (!shows(object))
        {
            continue;
        }

        QStringList groups;

        for (const QJsonValue& g : object.value(u"host_groups").toArray())
        {
            groups << g.toString();
        }

        const bool away = presence == u"Offline" || presence == u"NeverSeen";
        rows << QVariantMap
        {
            {
                "key",
                id
            },
            {
                "text",
                MachinesModel::displayName(object)
            },
            {
                "line",
                (away ? QStringList{ tr("Offline") } + groups : groups).join(QStringLiteral(", "))
            },
            {
                "ticked",
                m_on.contains(id)
            }
        };
    }

    m_rows.put(rows);
    emit changed();
}

bool TargetModel::allShown() const
{
    const auto& rows = m_rows.rows();

    const auto matches = [](const QVariantMap& r)
    {
        return r.value("ticked").toBool();
    };

    return !rows.isEmpty() && std::ranges::all_of(rows, matches);
}

QStringList TargetModel::chosenNames() const
{
    QStringList names;

    for (const QJsonValue& machine : m_all)
    {
        if (m_on.contains(machine[u"id"].toString()))
        {
            names << MachinesModel::displayName(machine.toObject());
        }
    }

    return names;
}

QString TargetModel::text() const
{
    if (m_kind == Everyone)
    {
        return tr("Every machine");
    }

    if (m_kind == Nobody)
    {
        return {};
    }

    const QStringList names = m_kind == Chosen ? chosenNames() : m_groups.chosen();
    const QString shown = names.mid(0, 6).join(QStringLiteral(", "));
    const QString all = names.size() > 6 ? tr("%1 and %2 more").arg(shown).arg(names.size() - 6) : shown;

    return m_kind == Groups && !names.isEmpty() ? tr("Groups: %1").arg(all) : all;
}

void TargetModel::toggle(const QString& machine)
{
    if (m_on.removeAll(machine) == 0)
    {
        m_on << machine;
    }

    put();
}

void TargetModel::tickShown()
{
    const bool off = allShown();
    const QList<QVariantMap> rows = m_rows.rows();
    for (const QVariantMap& r : rows)
    {
        const QString id = r.value("key").toString();

        m_on.removeAll(id);

        if (!off)
        {
            m_on << id;
        }
    }

    put();
}

void TargetModel::clear()
{
    m_on.clear();
    m_onlyTicked = false;
    put();
}

} // namespace updraft::fleet_ui
