#include "updraft/fleet_ui/SortingDesk.h"

#include <algorithm>

namespace updraft::fleet_ui
{

using base::Json;
using ui_style::Tone;

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

QString packages(int n)
{
    return n == 1 ? SortingDesk::tr("1 package") : SortingDesk::tr("%1 packages").arg(n);
}

QString machines(int n)
{
    return n == 1 ? SortingDesk::tr("1 machine") : SortingDesk::tr("%1 machines").arg(n);
}

}

SortingDesk::SortingDesk(ConsoleCore* core, CatalogStore* store, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_store(store),
      m_form(core, store),
      m_list({ "group", "text", "line" }),
      m_holds({ "text", "line" })
{
    connect(store, &CatalogStore::changed, this, &SortingDesk::refresh);
    connect(core->sorting(), &FleetSorting::changed, this, &SortingDesk::refresh);
    connect(core->client(), &QtFleetClient::machinesChanged, this, &SortingDesk::show);
    connect(core->session(), &SessionController::changed, this, &SortingDesk::changed);
    connect(&m_form, &SortingForm::finished, this,
            [this](const QString& key)
            {
                m_chosen = key; // the list has it with the next answer
                m_core->showNotice(tr("Saved."), Tone::Success);
                show();
            });
}

SortingForm::Kind SortingDesk::kindOf(const QString& key)
{
    static const QHash<QString, SortingForm::Kind> kinds
    {
        {
            QStringLiteral("collection"),
            SortingForm::Collection
        },
        {
            QStringLiteral("machines"),
            SortingForm::Machines
        },
        {
            QStringLiteral("smart"),
            SortingForm::Smart
        }
    };

    return kinds.value(key.section(u':', 0, 0), SortingForm::Software);
}

std::vector<std::string> SortingDesk::packagesIn(const std::string& category) const
{
    std::vector<std::string> out;

    for (const auto& p : m_store->catalog().packages)
    {
        const auto* c = m_store->catalog().category(p.category);
        if (c && (c->id == category || c->parent == category))
        {
            out.push_back(p.id);
        }
    }

    return out;
}

void SortingDesk::refresh()
{
    QList<QVariantMap> rows;
    const auto row =
        [&](const QString& kind, const std::string& id, const QString& group, const QString& text, const QString& line)
    {
        rows << QVariantMap
        {
            {
                "key",
                kind + u':' + q(id)
            },
            {
                "group",
                group
            },
            {
                "text",
                text
            },
            {
                "line",
                line
            }
        };
    };

    const auto& c = m_store->catalog();
    if (m_store->known())
    {
        for (const auto& top : c.categories)
        {
            if (!top.parent.empty())
            {
                continue;
            }

            row(QStringLiteral("software"), top.id, tr("Software categories"), q(top.name),
                packages(int(packagesIn(top.id).size())));

            for (const auto& under : c.categories)
            {
                if (under.parent == top.id)
                {
                    row(QStringLiteral("software"), under.id, tr("Software categories"),
                        tr("%1: %2").arg(q(top.name), q(under.name)), packages(int(packagesIn(under.id).size())));
                }
            }
        }

        for (const auto& one : c.collections)
        {
            row(QStringLiteral("collection"), one.id, tr("Collections"), q(one.name),
                packages(int(one.packages.size())));
        }
    }

    if (m_core->sorting()->known())
    {
        for (const auto& one : m_core->sorting()->categories().all())
        {
            QStringList names;

            for (const auto& v : one.values)
            {
                names << q(v.name);
            }

            row(QStringLiteral("machines"), one.id, tr("Machine categories"), q(one.name),
                names.isEmpty() ? tr("No values yet") : names.join(QStringLiteral(", ")));
        }

        for (const auto& g : m_core->sorting()->groups().all())
        {
            row(QStringLiteral("smart"), g.id, tr("Smart groups"), q(g.name), q(g.where).simplified());
        }
    }

    m_list.put(rows);

    if (m_list.rowOf(m_chosen) < 0 && !m_store->busy())
    {
        m_chosen = rows.isEmpty() ? QString() : rows.first().value("key").toString();
    }

    show();
}

void SortingDesk::choose(const QString& key)
{
    if (key == m_chosen || m_list.rowOf(key) < 0)
    {
        return;
    }

    m_chosen = key;
    show();
}

void SortingDesk::holdPackages(const std::vector<std::string>& ids)
{
    QList<QVariantMap> rows;

    for (const std::string& one : ids)
    {
        if (const auto* p = m_store->catalog().find(one))
        {
            rows << QVariantMap
            {
                {
                    "key",
                    q(one)
                },
                {
                    "text",
                    q(p->name)
                },
                {
                    "line",
                    q(p->summary)
                }
            };
        }
    }

    m_holds.put(rows);
    m_holdsTitle = tr("Packages");
    m_nothing = rows.isEmpty() ? tr("No package is in it.") : QString();
}

void SortingDesk::show()
{
    m_name = m_about = m_where = m_nothing = m_holdsTitle = QString();
    const std::string of = id().toStdString();
    const auto& c = m_store->catalog();
    const auto find = [&](const auto& all)
    {
        const auto it = std::find_if(all.begin(), all.end(),
                                     [&](const auto& one)
                                     {
                                         return one.id == of;
                                     });
        return it == all.end() ? nullptr : &*it;
    };

    if (const auto* one = kind() == SortingForm::Software ? c.category(of) : nullptr)
    {
        m_name = q(one->name);

        if (const auto* top = c.category(one->parent))
        {
            m_about = tr("Under %1").arg(q(top->name));
        }

        holdPackages(packagesIn(of));
    }
    else if (const auto* bundle = kind() == SortingForm::Collection ? find(c.collections) : nullptr)
    {
        m_name = q(bundle->name);
        m_about = q(bundle->summary);
        holdPackages(bundle->packages);
    }
    else if (const auto* sorts =
                 kind() == SortingForm::Machines ? find(m_core->sorting()->categories().all()) : nullptr)
    {
        m_name = q(sorts->name);
        QList<QVariantMap> rows;
        int with = 0;

        for (const auto& v : sorts->values)
        {
            const int n = m_core->sorting()->machines(q(sorts->tag(v)));
            with += n;

            rows << QVariantMap
            {
                {
                    "key",
                    q(sorts->tag(v))
                },
                {
                    "text",
                    q(v.name)
                },
                {
                    "line",
                    machines(n)
                }
            };
        }

        m_nothing = rows.isEmpty() ? tr("It has no values yet.") : QString();

        if (!rows.isEmpty())
        {
            rows << QVariantMap
            {
                {
                    "key",
                    "-"
                },
                {
                    "text",
                    tr("Not set")
                },
                {
                    "line",
                    machines(std::max(0, int(m_core->client()->machines().size()) - with))
                }
            };
        }

        m_holds.put(rows);
        m_holdsTitle = tr("Values");
        int waiting = 0;

        for (auto it = m_core->sorting()->loose().cbegin(); it != m_core->sorting()->loose().cend(); ++it)
        {
            waiting += it.key().startsWith(id() + u'.');
        }

        if (waiting > 0)
        {
            m_about = waiting == 1 ? tr("One tag looks like a value of it. Edit it to take it over.")
                                   : tr("%1 tags look like values of it. Edit it to take them over.").arg(waiting);
        }
    }
    else if (const auto* group = kind() == SortingForm::Smart ? m_core->sorting()->groups().find(of) : nullptr)
    {
        m_name = q(group->name);
        m_where = q(group->where);
        m_holds.put({});
    }
    else
    {
        m_holds.put({});
    }

    emit changed();
}

QString SortingDesk::kindText() const
{
    static const QStringList texts
    {
        tr("Software category"), tr("Collection"), tr("Machine category"), tr("Smart group")
    };

    return m_name.isEmpty() ? QString() : texts[kind()];
}

int SortingDesk::placeOf() const
{
    const auto& all = m_core->sorting()->categories().all();
    return int(std::find_if(all.begin(), all.end(),
                            [of = id().toStdString()](const auto& c)
                            {
                                return c.id == of;
                            }) -
               all.begin());
}

QString SortingDesk::whyNotRemove() const
{
    if (m_chosen.isEmpty())
    {
        return {};
    }

    if (const QString why = whyNot(); !why.isEmpty())
    {
        return why;
    }

    const std::string of = id().toStdString();
    if (kind() == SortingForm::Software)
    {
        const auto& all = m_store->catalog().categories;
        if (std::any_of(all.begin(), all.end(),
                        [&](const auto& c)
                        {
                            return c.parent == of;
                        }))
        {
            return tr("It has categories under it.");
        }

        const int n = int(packagesIn(of).size());
        return n == 0 ? QString() : n == 1 ? tr("1 package is in it.") : tr("%1 packages are in it.").arg(n);
    }

    if (kind() != SortingForm::Machines)
    {
        return {};
    }

    int n = 0;

    for (const QVariantMap& row : m_holds.rows())
    {
        if (const QString tag = row.value("key").toString(); tag != u"-")
        {
            n += m_core->sorting()->machines(tag);
        }
    }

    return n == 0   ? QString()
           : n == 1 ? tr("1 machine has a value of it.")
                    : tr("%1 machines have a value of it.").arg(n);
}

// ---- in place of the list

int SortingDesk::state() const
{
    if (m_list.count() > 0)
    {
        return Shown;
    }

    if (m_core->sorting()->known() && m_store->state() != CatalogStore::Loading &&
        m_store->state() != CatalogStore::Failed)
    {
        return Empty;
    }

    return !m_core->sorting()->problem().isEmpty() || m_store->state() == CatalogStore::Failed ? Failed : Loading;
}

QString SortingDesk::title() const
{
    static const QHash<int, QString> titles
    {
        {
            Loading,
            tr("Loading")
        },
        {
            Empty,
            tr("No categories yet")
        },
        {
            Failed,
            tr("The categories can't be loaded")
        }
    };

    return titles.value(state());
}

QString SortingDesk::words() const
{
    return state() == Empty ? tr("Use “New” to make one.") : state() == Failed ? note() : QString();
}

QString SortingDesk::note() const
{
    if (!m_core->sorting()->known() && !m_core->sorting()->problem().isEmpty())
    {
        return m_core->sorting()->problem();
    }

    return m_store->state() == CatalogStore::Failed ? m_store->problem()
           : m_store->state() == CatalogStore::Nowhere
               ? tr("For software categories, choose in Settings where approved files are published.")
               : QString();
}

// ---- doing something

FleetSorting::Done SortingDesk::said(const QString& done) const
{
    return [core = m_core, done](const QString& why)
    {
        core->showNotice(why.isEmpty() ? done : why, why.isEmpty() ? Tone::Success : Tone::Danger);
    };
}

void SortingDesk::remove()
{
    if (m_name.isEmpty() || !whyNotRemove().isEmpty() || !m_ask)
    {
        return;
    }

    const auto go =
        [this, kind = kind(), of = id().toStdString(), done = said(tr("“%1” is removed.").arg(m_name)), name = m_name]
    {
        if (kind == SortingForm::Machines || kind == SortingForm::Smart)
        {
            const bool sorts = kind == SortingForm::Machines;
            const Json all = sorts ? m_core->sorting()->categories().toJson() : m_core->sorting()->groups().toJson();
            Json rest = Json::Array{};

            for (const Json& one : all.array())
            {
                if (one["id"].asString() != of)
                {
                    rest.push(one);
                }
            }

            return sorts ? m_core->sorting()->saveCategories(rest, done) : m_core->sorting()->saveGroups(rest, done);
        }

        CatalogStore::Edit e;
        e.changes.add(
            Json().set("do", kind == SortingForm::Software ? "remove-category" : "remove-collection").set("id", of));

        e.question =
        {
            tr("Remove “%1”").arg(name),
            tr("The catalogue without it."),
            {},
            tr("Approve")
        };

        m_store->submit(std::move(e), done);
    };

    const bool approves =
        (kind() == SortingForm::Software || kind() == SortingForm::Collection) && !m_store->byServer();
    if (approves)
    {
        return go(); // the question for the key is the question
    }

    m_ask(
    {
        tr("Remove “%1”?").arg(m_name),
        kind() == SortingForm::Collection ? tr("The packages in it stay.")
        : kind() == SortingForm::Smart    ? tr("The machines in it stay as they are.")
                                          : tr("Nothing is in it."),
        tr("Remove")
    },
          go);
}

void SortingDesk::move(int by)
{
    if (by < 0 ? !canUp() : !canDown())
    {
        return;
    }

    const Json now = m_core->sorting()->categories().toJson();
    Json::Array all = now.array();
    std::swap(all[std::size_t(placeOf())], all[std::size_t(placeOf() + (by < 0 ? -1 : 1))]);
    m_core->sorting()->saveCategories(Json(std::move(all)), said(tr("Moved.")));
}

void SortingDesk::open(const QString& held)
{
    if (kind() == SortingForm::Machines)
    {
        emit machinesWanted(id(), held);
    }
    else
    {
        emit packageWanted(held);
    }
}

void SortingDesk::showMachines()
{
    emit smartGroupWanted(id());
}

void SortingDesk::retry()
{
    m_core->sorting()->load();
    m_store->load();
}

} // namespace updraft::fleet_ui
