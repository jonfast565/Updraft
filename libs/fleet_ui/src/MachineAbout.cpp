#include "updraft/fleet_ui/MachineAbout.h"
#include "updraft/fleet/MachineTags.h"
#include "updraft/fleet_ui/MachinesModel.h"

#include <algorithm>

namespace updraft::fleet_ui
{

using fleet::MachineTags;

MachineAbout::MachineAbout(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_rows({ "text", "change" }),
      m_values({ "name", "options", "at" })
{}

void MachineAbout::begin(const QStringList& machines)
{
    m_machines = {};
    m_tags.clear();
    m_set.clear();

    for (const QString& id : machines)
    {
        m_machines << m_core->machineById(id);
    }

    for (const QString& tag : MachinesModel::tagsOf(m_machines))
    {
        if (m_core->sorting()->isValue(tag))
        {
            continue;
        }

        const int on = int(std::count_if(m_machines.begin(), m_machines.end(),
                                         [&](const QJsonValue& m)
                                         {
                                             return m.toObject().value(u"tags").toArray().contains(tag);
                                         }));
        m_tags << Tag
        {
            tag,
            on,
            Kept
        };
    }

    putValues();
    put();
    emit asked();
}

void MachineAbout::put()
{
    QList<QVariantMap> rows;

    for (const Tag& t : m_tags)
    {
        const bool some = several() && t.state != Added && t.on < m_machines.size();
        rows << QVariantMap
        {
            {
                "key",
                t.name
            },
            {
                "text",
                some ? tr("%1 (%2 of %3)").arg(t.name).arg(t.on).arg(m_machines.size()) : t.name
            },
            {
                "change",
                t.state
            }
        };
    }

    m_rows.put(rows);
    emit changed();
}

QString MachineAbout::title() const
{
    return several() ? tr("Tags of %1 machines").arg(m_machines.size())
                     : tr("Tags and note of %1").arg(MachinesModel::displayName(m_machines[0].toObject()));
}

QStringList MachineAbout::ids() const
{
    QStringList out;

    for (const QJsonValue& m : m_machines)
    {
        out << m.toObject().value(u"id").toString();
    }

    return out;
}

int MachineAbout::now(const Category& c) const
{
    int all = -2;

    for (const QJsonValue& m : m_machines)
    {
        const QJsonArray tags = m.toObject().value(u"tags").toArray();
        const auto it = std::find_if(c.values.begin(), c.values.end(),
                                     [&](const auto& v)
                                     {
                                         return tags.contains(QString::fromStdString(c.tag(v)));
                                     });
        const int at = it == c.values.end() ? 0 : int(it - c.values.begin()) + 1;

        if (all != -2 && at != all)
        {
            return -1;
        }

        all = at;
    }

    return std::max(all, 0);
}

void MachineAbout::putValues()
{
    QList<QVariantMap> rows;

    for (const Category& c : m_core->sorting()->categories().all())
    {
        if (c.values.empty())
        {
            continue;
        }

        const QString id = QString::fromStdString(c.id);
        const int is = now(c), at = m_set.value(id, is), before = is < 0 ? 1 : 0;
        QStringList options{ tr("Not set") };

        for (const auto& v : c.values)
        {
            options << QString::fromStdString(v.name);
        }

        if (before)
        {
            options.prepend(tr("Different"));
        }

        rows << QVariantMap
        {
            {
                "key",
                id
            },
            {
                "name",
                QString::fromStdString(c.name)
            },
            {
                "options",
                options
            },
            {
                "at",
                at + before
            }
        };
    }

    m_values.put(rows);
}

void MachineAbout::setValue(const QString& category, int option)
{
    for (const Category& c : m_core->sorting()->categories().all())
    {
        if (c.id != category.toStdString())
        {
            continue;
        }

        const int is = now(c), to = option - (is < 0 ? 1 : 0);
        if (to == is || to > int(c.values.size()))
        {
            m_set.remove(category);
        }
        else
        {
            m_set.insert(category, to);
        }
    }

    putValues();
    emit changed();
}

QStringList MachineAbout::of(State s) const
{
    QStringList out;

    for (const Tag& t : m_tags)
    {
        if (t.state == s)
        {
            out << t.name;
        }
    }

    return out;
}

QStringList MachineAbout::suggestions(const QString& typed) const
{
    QStringList out;

    const QString start = typed.trimmed().toLower();
    for (const QString& t : MachinesModel::tagsOf(m_core->client()->machines()))
    {
        if (t.startsWith(start) && !m_core->sorting()->isValue(t) &&
            std::none_of(m_tags.begin(), m_tags.end(),
                         [&](const Tag& had)
                         {
                             return had.name == t;
                         }))
        {
            out << t;
        }
    }

    return out.mid(0, 6);
}

QString MachineAbout::tagProblem(const QString& typed) const
{
    if (typed.trimmed().isEmpty())
    {
        return {};
    }

    if (!MachineTags::valid(MachineTags::tidy(typed.toStdString())))
    {
        return tr("At most 40 lower-case letters, digits, “.”, “_” or “-”.");
    }

    const auto* category = m_core->sorting()->categories().owner(MachineTags::tidy(typed.toStdString()));
    if (category && !category->values.empty())
    {
        return tr("%1 is a category: choose a value there.").arg(QString::fromStdString(category->name));
    }

    const auto kept = m_tags.size() - of(Removed).size();
    return kept >= qsizetype(MachineTags::kMaxTags) ? tr("At most %1 tags.").arg(MachineTags::kMaxTags) : QString();
}

bool MachineAbout::add(const QString& typed)
{
    if (typed.trimmed().isEmpty() || !tagProblem(typed).isEmpty())
    {
        return false;
    }

    const QString tag = QString::fromStdString(MachineTags::tidy(typed.toStdString()));
    const auto had = std::find_if(m_tags.begin(), m_tags.end(),
                                  [&](const Tag& t)
                                  {
                                      return t.name == tag;
                                  });
    if (had == m_tags.end())
    {
        m_tags << Tag
        {
            tag,
            0,
            Added
        };
    }
    else
    {
        had->state = had->on == m_machines.size() ? Kept : Added; // on some of them: now on all
    }

    put();
    return true;
}

void MachineAbout::flip(const QString& tag)
{
    const auto t = std::find_if(m_tags.begin(), m_tags.end(),
                                [&](const Tag& x)
                                {
                                    return x.name == tag;
                                });

    if (t == m_tags.end())
    {
        return;
    }

    if (t->state == Added && t->on == 0)
    {
        m_tags.erase(t);
    }
    else
    {
        t->state = t->state == Kept ? Removed : Kept;
    }

    put();
}

QString MachineAbout::noteProblem(const QString& note) const
{
    return MachineTags::validNote(note.toStdString()) ? QString()
                                                      : tr("At most %1 characters.").arg(MachineTags::kMaxNoteChars);
}

// The values first: when those are refused, nothing else is changed.
void MachineAbout::save(const QString& note)
{
    if (m_machines.isEmpty() || !m_core->operatorOrSay() || (!several() && !noteProblem(note).isEmpty()))
    {
        return;
    }

    base::Json set = base::Json::Object{};

    for (const Category& c : m_core->sorting()->categories().all())
    {
        if (const auto it = m_set.constFind(QString::fromStdString(c.id));
            it != m_set.cend() && *it <= int(c.values.size()))
        {
            set.set(c.id, *it == 0 ? base::Json() : base::Json(c.values[std::size_t(*it) - 1].id));
        }
    }

    if (set.size() == 0)
    {
        return saveTags(note);
    }

    m_core->sorting()->setValues(ids(), set,
                                 [this, self = QPointer(this), note,
                                  tags = !of(Added).isEmpty() || !of(Removed).isEmpty() ||
                                         (!several() && note.trimmed() != this->note())](const QString& why)
                                 {
                                     if (!self)
                                     {
                                         return;
                                     }

                                     if (!why.isEmpty())
                                     {
                                         return m_core->showNotice(why, ui_style::Tone::Danger);
                                     }

                                     tags ? saveTags(note) : m_core->showNotice(tr("Saved."), ui_style::Tone::Success);
                                 });
}

void MachineAbout::saveTags(const QString& note)
{
    QJsonObject body;

    for (const auto& [name, state] : { std::pair{ "add", Added }, std::pair{ "remove", Removed } })
    {
        if (const QStringList tags = of(state); !tags.isEmpty())
        {
            body.insert(QLatin1String(name), QJsonArray::fromStringList(tags));
        }
    }

    if (!several())
    {
        if (note.trimmed() != this->note() || body.isEmpty())
        {
            body.insert(QStringLiteral("note"), note.trimmed());
        }

        return m_core->send("PUT", QStringLiteral("/admin/machines/%1/about").arg(ids().first()), body, tr("Saved."));
    }

    if (body.isEmpty())
    {
        return;
    }

    body.insert(QStringLiteral("machines"), QJsonArray::fromStringList(ids()));
    m_core->send("POST", QStringLiteral("/admin/tags"), body, tr("Saved."));
}

} // namespace updraft::fleet_ui
