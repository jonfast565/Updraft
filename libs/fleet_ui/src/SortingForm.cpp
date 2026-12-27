#include "updraft/fleet_ui/SortingForm.h"

#include "updraft/base/Text.h"
#include "updraft/fleet_ui/RuleForm.h"
#include "updraft/qt_convert/QtText.h"

#include <algorithm>

namespace updraft::fleet_ui
{

using base::Json;
using fleet::MachineCategories;
using fleet::SmartGroups;

namespace
{

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

template <typename List>
auto at(List& list, const std::string& id)
{
    return std::find_if(list.begin(), list.end(),
                        [&](const auto& one)
                        {
                            return one.id == id;
                        });
}

template <typename List>
bool has(const List& list, const std::string& id)
{
    return at(list, id) != list.end();
}

}

SortingForm::SortingForm(ConsoleCore* core, CatalogStore* store, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_store(store),
      m_packages(
          [](const QString&)
          {
              return tr("Not in the catalogue.");
          }),
      m_rows({ "name", "note", "whyNot" })
{
    connect(&m_packages, &PickModel::changed, this, &SortingForm::touched);
    connect(store, &CatalogStore::changed, this, &SortingForm::changed);
    connect(core->sorting(), &FleetSorting::changed, this,
            [this]
            {
                showValues();
                emit changed();
            });
}

void SortingForm::begin(Kind kind, const QString& id)
{
    m_kind = kind;
    m_id = id;
    m_name = m_parent = m_summary = m_where = m_refused = QString();
    m_values.clear();
    QStringList offered;

    for (const auto& p : m_store->catalog().packages)
    {
        offered << q(p.id);
    }

    m_packages.offer(offered);
    m_packages.choose({});
    fill();
    m_before = state();
    showValues();
    ++m_turn;
    emit changed();
    emit asked();
}

void SortingForm::fill()
{
    const std::string id = m_id.toStdString();
    const auto& c = m_store->catalog();

    if (m_kind == Software)
    {
        if (const auto* one = c.category(id))
        {
            m_name = q(one->name);
            m_parent = q(one->parent);
        }
    }

    if (m_kind == Collection)
    {
        if (const auto it = at(c.collections, id); it != c.collections.end())
        {
            m_name = q(it->name);
            m_summary = q(it->summary);
            m_packages.choose(QtText::fromStd(it->packages));
        }
    }

    const auto& all = m_core->sorting()->categories().all();
    if (m_kind == Machines)
    {
        if (const auto it = at(all, id); it != all.end())
        {
            m_name = q(it->name);
            m_values = it->values;
        }
    }

    if (m_kind == Smart)
    {
        if (const auto* g = m_core->sorting()->groups().find(id))
        {
            m_name = q(g->name);
            m_where = q(g->where);
        }
    }
}

void SortingForm::touched()
{
    m_refused.clear();
    emit changed();
}

QString SortingForm::state() const
{
    QStringList all{ m_name, m_parent, m_summary, m_where };
    all += m_packages.chosen();

    for (const auto& v : m_values)
    {
        all << q(v.id) << q(v.name);
    }

    return all.join(QChar(0));
}

QString SortingForm::title() const
{
    static const QStringList fresh
    {
        tr("New software category"), tr("New collection"), tr("New machine category"), tr("New smart group")
    };

    return existing() ? tr("Edit %1").arg(m_before.section(QChar(0), 0, 0)) : fresh[m_kind];
}

// ---- its id

bool SortingForm::taken(const QString& id) const
{
    const std::string s = id.toStdString();
    switch (m_kind)
    {
    case Software:
        return m_store->catalog().category(s);
    case Collection:
        return has(m_store->catalog().collections, s);
    case Machines:
        return has(m_core->sorting()->categories().all(), s);
    default:
        return m_core->sorting()->groups().find(s);
    }
}

// A name in letters that an id can't have still gets one.
QString SortingForm::freshId() const
{
    if (existing())
    {
        return m_id;
    }

    static const QStringList other
    {
        QStringLiteral("category"), QStringLiteral("collection"), QStringLiteral("category"), QStringLiteral("group")
    };

    QString id = q(MachineCategories::idFor(m_name.toStdString())).left(24);

    while (id.endsWith(u'-'))
    {
        id.chop(1);
    }

    if (!MachineCategories::validId(id.toStdString()))
    {
        id = other[m_kind];
    }

    const QString first = id;
    for (int n = 2; taken(id); ++n)
    {
        id = first + u'-' + QString::number(n);
    }

    return id;
}

// ---- its fields

QString SortingForm::nameProblem() const
{
    if (m_name.trimmed().isEmpty())
    {
        return {};
    }

    if (!MachineCategories::validName(m_name.toStdString()))
    {
        return tr("One line of at most %1 characters.").arg(int(MachineCategories::kMaxNameChars));
    }

    const auto same = [this](const auto& all)
    {
        return std::any_of(all.begin(), all.end(),
                           [this](const auto& one)
                           {
                               return q(one.id) != m_id &&
                                      q(one.name).compare(m_name.trimmed(), Qt::CaseInsensitive) == 0;
                           });
    };

    const bool there = m_kind == Software     ? same(m_store->catalog().categories)
                       : m_kind == Collection ? same(m_store->catalog().collections)
                       : m_kind == Machines   ? same(m_core->sorting()->categories().all())
                                              : same(m_core->sorting()->groups().all());
    return there ? tr("There is one with this name.") : QString();
}

QStringList SortingForm::parents() const
{
    QStringList out{ tr("None") };

    for (const auto& c : m_store->catalog().categories)
    {
        if (c.parent.empty() && q(c.id) != m_id)
        {
            out << q(c.name);
        }
    }

    return out;
}

int SortingForm::parentAt() const
{
    int n = 0;
    for (const auto& c : m_store->catalog().categories)
    {
        if (!c.parent.empty() || q(c.id) == m_id)
        {
            continue;
        }

        ++n;

        if (q(c.id) == m_parent)
        {
            return n;
        }
    }

    return 0;
}

void SortingForm::setParentAt(int wanted)
{
    m_parent.clear();

    int n = 0;
    for (const auto& c : m_store->catalog().categories)
    {
        if (c.parent.empty() && q(c.id) != m_id && ++n == wanted)
        {
            m_parent = q(c.id);
        }
    }

    touched();
}

QString SortingForm::parentProblem() const
{
    if (m_kind != Software || m_parent.isEmpty() || !existing())
    {
        return {};
    }

    const auto& all = m_store->catalog().categories;
    return std::any_of(all.begin(), all.end(),
                       [this](const auto& c)
                       {
                           return q(c.parent) == m_id;
                       })
               ? tr("It has categories under it, so it stays at the top.")
               : QString();
}

QString SortingForm::summaryProblem() const
{
    if (m_kind != Collection || m_summary.trimmed().isEmpty())
    {
        return {};
    }

    std::string why;
    const Json one = Json().set("id", "x").set("name", "x").set("summary", m_summary.trimmed().toStdString());
    Catalog::parse(Json()
                       .set("format", 1)
                       .set("serial", 1)
                       .set("issued", "2026-01-01T00:00:00Z")
                       .set("collections", Json::Array{ one })
                       .dump(),
                   &why);
    return RuleForm::said(why.starts_with("collection x: ") ? why.substr(14) : why);
}

void SortingForm::setWhere(const QString& w)
{
    if (w == m_where)
    {
        return;
    }

    m_where = w;
    touched();
}

QString SortingForm::whereProblem() const
{
    return m_kind != Smart || m_where.trimmed().isEmpty()
               ? QString()
               : RuleForm::said(SmartGroups::whereProblem(m_where.trimmed().toStdString()));
}

// ---- the values of a machine category

void SortingForm::showValues()
{
    QList<QVariantMap> rows;

    for (const auto& v : m_values)
    {
        const int n = existing() ? m_core->sorting()->machines(m_id + u'.' + q(v.id)) : 0;
        const QString on = n == 1 ? tr("1 machine") : tr("%1 machines").arg(n);
        rows << QVariantMap
        {
            {
                "key",
                q(v.id)
            },
            {
                "name",
                q(v.name)
            },
            {
                "note",
                n > 0 ? on : tr("Not used")
            },
            {
                "whyNot",
                n > 0 ? tr("%1 have it.").arg(on) : QString()
            }
        };
    }

    m_rows.put(rows);
}

QVariantList SortingForm::loose() const
{
    QVariantList out;

    if (m_kind != Machines)
    {
        return out;
    }

    const QString before = freshId() + u'.';
    const auto& all = m_core->sorting()->loose();
    for (auto it = all.cbegin(); it != all.cend(); ++it)
    {
        if (const std::string id = it.key().mid(before.size()).toStdString();
            it.key().startsWith(before) && !has(m_values, id))
        {
            out << QVariantMap
            {
                {
                    "id",
                    q(id)
                },
                {
                    "text",
                    tr("%1 (%2)").arg(q(id)).arg(it.value())
                }
            };
        }
    }

    return out;
}

QString SortingForm::valueProblem(const QString& name) const
{
    const std::string s = name.trimmed().toStdString();

    if (s.empty())
    {
        return {};
    }

    if (!MachineCategories::validName(s))
    {
        return tr("One line of at most %1 characters.").arg(int(MachineCategories::kMaxNameChars));
    }

    return std::any_of(m_values.begin(), m_values.end(),
                       [&](const auto& v)
                       {
                           return q(v.name).compare(name.trimmed(), Qt::CaseInsensitive) == 0;
                       })
               ? tr("It is there already.")
               : QString();
}

bool SortingForm::addValue(const QString& name)
{
    if (name.trimmed().isEmpty() || !valueProblem(name).isEmpty())
    {
        return false;
    }

    std::string id = MachineCategories::idFor(name.trimmed().toStdString()).substr(0, 30);

    while (!id.empty() && id.back() == '-')
    {
        id.pop_back();
    }

    if (!MachineCategories::validId(id))
    {
        id = "value";
    }

    const std::string first = id;
    for (int n = 2; has(m_values, id); ++n)
    {
        id = first + "-" + std::to_string(n);
    }

    m_values.push_back({ id, name.trimmed().toStdString() });
    showValues();
    touched();
    return true;
}

void SortingForm::takeLoose(const QString& id)
{
    if (has(m_values, id.toStdString()))
    {
        return;
    }

    m_values.push_back({ id.toStdString(), id.toStdString() });
    showValues();
    touched();
}

void SortingForm::renameValue(const QString& id, const QString& name)
{
    const auto it = at(m_values, id.toStdString());

    if (it == m_values.end() || q(it->name) == name)
    {
        return;
    }

    it->name = name.toStdString(); // the rows keep what is typed: only what is judged changes
    touched();
}

void SortingForm::removeValue(const QString& id)
{
    if (existing() && m_core->sorting()->machines(m_id + u'.' + id) > 0)
    {
        return;
    }

    std::erase_if(m_values,
                  [s = id.toStdString()](const auto& v)
                  {
                      return v.id == s;
                  });
    showValues();
    touched();
}

// ---- saving

SortingForm::Category SortingForm::category() const
{
    return { freshId().toStdString(), m_name.trimmed().toStdString(), m_values };
}

Json SortingForm::machineList(std::string* why) const
{
    Json list = Json::Array{};
    const auto put = [&](const Category& c)
    {
        Json values = Json::Array{};

        for (const auto& v : c.values)
        {
            values.push(Json().set("id", v.id).set("name", base::Text::trimmed(v.name)));
        }

        list.push(Json().set("id", c.id).set("name", c.name).set("values", std::move(values)));
    };

    for (const Category& c : m_core->sorting()->categories().all())
    {
        put(existing() && q(c.id) == m_id ? category() : c);
    }

    if (!existing())
    {
        put(category());
    }

    MachineCategories::parse(list, why);
    return list;
}

Json SortingForm::groupList(std::string* why) const
{
    Json list = Json::Array{};

    const SmartGroups::Group mine
    {
        freshId().toStdString(),
        m_name.trimmed().toStdString(),
        m_where.trimmed().toStdString()
    };

    const auto put = [&](const SmartGroups::Group& g)
    {
        list.push(Json().set("id", g.id).set("name", g.name).set("where", g.where));
    };

    for (const auto& g : m_core->sorting()->groups().all())
    {
        put(existing() && q(g.id) == m_id ? mine : g);
    }

    if (!existing())
    {
        put(mine);
    }

    SmartGroups::parse(list, why);
    return list;
}

CatalogStore::Edit SortingForm::edit() const
{
    CatalogStore::Edit e;
    Json change = Json()
                      .set("do", m_kind == Software ? "category" : "collection")
                      .set("id", freshId().toStdString())
                      .set("name", m_name.trimmed().toStdString());

    if (m_kind == Software && !m_parent.isEmpty())
    {
        change.set("parent", m_parent.toStdString());
    }

    if (m_kind == Collection && !m_summary.trimmed().isEmpty())
    {
        change.set("summary", m_summary.trimmed().toStdString());
    }

    if (m_kind == Collection)
    {
        Json packages = Json::Array{};

        for (const QString& p : m_packages.chosen())
        {
            packages.push(p.toStdString());
        }

        change.set("packages", std::move(packages));
    }

    e.changes.add(std::move(change));

    e.question =
    {
        tr("Approve “%1”").arg(m_name.trimmed()),
        tr("The catalogue with this change."),
        {},
        tr("Approve")
    };

    return e;
}

QString SortingForm::whyNot(ConsoleCore* core, const CatalogStore* store, Kind kind)
{
    if (kind == Software || kind == Collection)
    {
        return store->whyNot();
    }

    if (!core->sorting()->known())
    {
        return core->sorting()->problem().isEmpty() ? tr("The categories are not loaded.") : core->sorting()->problem();
    }

    if (kind == Machines)
    {
        return core->sorting()->whyNotApprove();
    }

    return core->session()->gate()->may("operator") ? QString() : core->session()->gate()->why("operator");
}

QString SortingForm::verb() const
{
    return (m_kind == Software || m_kind == Collection) && !m_store->byServer() ? tr("Approve…") : tr("Save");
}

QString SortingForm::whyNot() const
{
    if (const QString why = whyNot(m_core, m_store, m_kind); !why.isEmpty())
    {
        return why;
    }

    if (m_name.trimmed().isEmpty())
    {
        return tr("Give it a name.");
    }

    if (!nameProblem().isEmpty() || !parentProblem().isEmpty() || !summaryProblem().isEmpty() ||
        !whereProblem().isEmpty())
    {
        return tr("Something above is not right.");
    }

    if (m_kind == Smart && m_where.trimmed().isEmpty())
    {
        return tr("Say which machines are in it.");
    }

    if (state() == m_before)
    {
        return tr("Nothing is different yet.");
    }

    std::string why;

    if (m_kind == Machines)
    {
        machineList(&why);
    }

    if (m_kind == Smart)
    {
        groupList(&why);
    }

    return RuleForm::said(why);
}

void SortingForm::save()
{
    if (!whyNot().isEmpty())
    {
        return;
    }

    static const QStringList prefix
    {
        QStringLiteral("software:"), QStringLiteral("collection:"), QStringLiteral("machines:"),
        QStringLiteral("smart:")
    };

    const auto done = [self = QPointer(this), turn = m_turn, key = prefix[m_kind] + freshId()](const QString& why)
    {
        if (!self || turn != self->m_turn)
        {
            return;
        }

        self->m_refused = why;
        emit self->changed();

        if (why.isEmpty())
        {
            emit self->finished(key);
        }
    };

    if (m_kind == Machines)
    {
        return m_core->sorting()->saveCategories(machineList(nullptr), done);
    }

    if (m_kind == Smart)
    {
        return m_core->sorting()->saveGroups(groupList(nullptr), done);
    }

    m_store->submit(edit(), done);
}

} // namespace updraft::fleet_ui
