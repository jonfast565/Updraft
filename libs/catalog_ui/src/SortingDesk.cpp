#include "updraft/catalog_ui/SortingDesk.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_forms/QtFleetClient.h"

#include <algorithm>

namespace updraft::fleet_ui
{

using base::Json;
using ui_style::Tone;

QString SortingDesk::q(const std::string& s)
{
    return QString::fromStdString(s);
}

QString SortingDesk::packages(int n)
{
    return n == 1 ? SortingDesk::tr("1 package") : SortingDesk::tr("%1 packages").arg(n);
}

QString SortingDesk::machines(int n)
{
    return n == 1 ? SortingDesk::tr("1 machine") : SortingDesk::tr("%1 machines").arg(n);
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

    const auto onFinished = [this](const QString& key)
    {
        m_chosen = m_saved = key; // the list has it with one of the next answers
        m_core->showNotice(tr("Saved."), Tone::Success);
        show();
    };

    connect(&m_form, &SortingForm::finished, this, onFinished);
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
        const auto* otherCategory = m_store->catalog().category(p.category);
        if (otherCategory && (otherCategory->id == category || otherCategory->parent == category))
        {
            out.push_back(p.id);
        }
    }

    return out;
}

void SortingDesk::refresh()
{
    QList<QVariantMap> rows;

    if (m_store->known())
    {
        rows << softwareRows();
    }

    if (m_core->sorting()->known())
    {
        rows << machineRows();
    }

    m_list.put(rows);

    const bool there = m_list.rowOf(m_chosen) >= 0;
    const bool comes = m_chosen == m_saved && !rows.isEmpty(); // an older answer may be first

    if (there || rows.isEmpty())
    {
        m_saved.clear();
    }

    if (!there && !comes && !m_store->busy())
    {
        m_chosen = rows.isEmpty() ? QString() : rows.first().value("key").toString();
    }

    show();
}

QVariantMap SortingDesk::row(const QString& key, const QString& group, const QString& text, const QString& line)
{
    return QVariantMap{ { "key", key }, { "group", group }, { "text", text }, { "line", line } };
}

QList<QVariantMap> SortingDesk::softwareRows() const
{
    const auto& catalog = m_store->catalog();
    QList<QVariantMap> rows;

    for (const auto& top : catalog.categories)
    {
        if (top.parent.empty())
        {
            rows << categoryRow(top, q(top.name)) << rowsUnder(top);
        }
    }

    for (const auto& collection : catalog.collections)
    {
        rows << row(QStringLiteral("collection:") + q(collection.id), tr("Collections"), q(collection.name),
                    packages(int(collection.packages.size())));
    }

    return rows;
}

QVariantMap SortingDesk::categoryRow(const Catalog::Category& category, const QString& text) const
{
    return row(QStringLiteral("software:") + q(category.id), tr("Software categories"), text,
               packages(int(packagesIn(category.id).size())));
}

QList<QVariantMap> SortingDesk::rowsUnder(const Catalog::Category& top) const
{
    QList<QVariantMap> rows;

    for (const auto& under : m_store->catalog().categories)
    {
        if (under.parent == top.id)
        {
            rows << categoryRow(under, tr("%1: %2").arg(q(top.name), q(under.name)));
        }
    }

    return rows;
}

QList<QVariantMap> SortingDesk::machineRows() const
{
    QList<QVariantMap> rows;

    for (const auto& category : m_core->sorting()->categories().all())
    {
        QStringList names;

        for (const auto& value : category.values)
        {
            names << q(value.name);
        }

        rows << row(QStringLiteral("machines:") + q(category.id), tr("Machine categories"), q(category.name),
                    names.isEmpty() ? tr("No values yet") : names.join(QStringLiteral(", ")));
    }

    for (const auto& group : m_core->sorting()->groups().all())
    {
        rows << row(QStringLiteral("smart:") + q(group.id), tr("Smart groups"), q(group.name),
                    q(group.where).simplified());
    }

    return rows;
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
        if (const auto* found = m_store->catalog().find(one))
        {
            rows << QVariantMap
            {
                {
                    "key",
                    q(one)
                },
                {
                    "text",
                    q(found->name)
                },
                {
                    "line",
                    q(found->summary)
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

    const bool holds = showSoftware() || showCollection() || showCategory();
    if (!holds)
    {
        showSmartGroup();
        m_holds.put({});
    }

    emit changed();
}

bool SortingDesk::showSoftware()
{
    const auto& catalog = m_store->catalog();
    const std::string chosen = id().toStdString();
    const auto* category = kind() == SortingForm::Software ? catalog.category(chosen) : nullptr;

    if (!category)
    {
        return false;
    }

    m_name = q(category->name);

    if (const auto* top = catalog.category(category->parent))
    {
        m_about = tr("Under %1").arg(q(top->name));
    }

    holdPackages(packagesIn(chosen));
    return true;
}

bool SortingDesk::showCollection()
{
    if (kind() != SortingForm::Collection)
    {
        return false;
    }

    const auto isChosen = [chosen = id().toStdString()](const auto& collection)
    {
        return collection.id == chosen;
    };

    const auto& all = m_store->catalog().collections;
    const auto collection = std::ranges::find_if(all, isChosen);

    if (collection == all.end())
    {
        return false;
    }

    m_name = q(collection->name);
    m_about = q(collection->summary);
    holdPackages(collection->packages);
    return true;
}

bool SortingDesk::showCategory()
{
    if (kind() != SortingForm::Machines)
    {
        return false;
    }

    const auto isChosen = [chosen = id().toStdString()](const auto& category)
    {
        return category.id == chosen;
    };

    const auto& all = m_core->sorting()->categories().all();
    const auto category = std::ranges::find_if(all, isChosen);

    if (category == all.end())
    {
        return false;
    }

    m_name = q(category->name);

    const QList<QVariantMap> rows = valueRows(*category);

    m_nothing = rows.isEmpty() ? tr("It has no values yet.") : QString();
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

    return true;
}

QList<QVariantMap> SortingDesk::valueRows(const fleet::MachineCategories::Category& category) const
{
    QList<QVariantMap> rows;
    int with = 0;

    for (const auto& value : category.values)
    {
        const QString tag = q(category.tag(value));
        const int count = m_core->sorting()->machines(tag);

        with += count;

        rows << QVariantMap
        {
            {
                "key",
                tag
            },
            {
                "text",
                q(value.name)
            },
            {
                "line",
                machines(count)
            }
        };
    }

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

    return rows;
}

void SortingDesk::showSmartGroup()
{
    const auto* group = kind() == SortingForm::Smart ? m_core->sorting()->groups().find(id().toStdString()) : nullptr;

    if (!group)
    {
        return;
    }

    m_name = q(group->name);
    m_where = q(group->where);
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

    auto hasId = [of = id().toStdString()](const auto& c)
    {
        return c.id == of;
    };

    return int(std::ranges::find_if(all, std::move(hasId)) - all.begin());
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

        const auto hasParent = [&](const auto& c)
        {
            return c.parent == of;
        };

        if (std::ranges::any_of(all, hasParent))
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

FleetSorting::Done SortingDesk::said(const QString& done) const
{
    return [core = m_core, done](const QString& why)
    {
        core->showNotice(why.isEmpty() ? done : why, why.isEmpty() ? Tone::Success : Tone::Danger);
    };
}

Json SortingDesk::without(const Json& all, const std::string& id)
{
    Json rest = Json::Array{};

    for (const Json& one : all.array())
    {
        if (one["id"].asString() != id)
        {
            rest.push(one);
        }
    }

    return rest;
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
            const Json rest = without(all, of);

            return sorts ? m_core->sorting()->saveCategories(rest, done) : m_core->sorting()->saveGroups(rest, done);
        }

        CatalogStore::Edit edit;

        edit.changes.add(
            Json().set("do", kind == SortingForm::Software ? "remove-category" : "remove-collection").set("id", of));

        edit.question =
        {
            tr("Remove “%1”").arg(name),
            tr("The catalogue without it."),
            {},
            tr("Approve")
        };

        m_store->submit(std::move(edit), done);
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

bool SortingDesk::ordered() const
{
    return kind() == SortingForm::Machines && m_core->sorting()->categories().all().size() > 1;
}

bool SortingDesk::canDown() const
{
    return ordered() && whyNot().isEmpty() && placeOf() + 1 < int(m_core->sorting()->categories().all().size());
}

} // namespace updraft::fleet_ui
