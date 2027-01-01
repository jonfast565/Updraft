#include "updraft/fleet_ui/MachinesDesk.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/console_core/MachineOrders.h"
#include "updraft/console_core/ResultsDesk.h"
#include "updraft/console_core/ScriptDesk.h"
#include "updraft/console_core/ServerCalls.h"
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/results/FleetCsv.h"
#include "updraft/rule_lang/Completion.h"
#include "updraft/rule_lang/RuleCompletion.h"

#include "machines/ChosenMachines.h"
#include "machines/ConditionSearch.h"
#include "machines/ValueFilter.h"

#include <QFileDialog>

#include <algorithm>

namespace updraft::fleet_ui
{

MachinesDesk::MachinesDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_list(&m_machines),
      m_condition(std::make_unique<ConditionSearch>(*this, core, &m_list)),
      m_categories(std::make_unique<ValueFilter>(core->sorting(), &m_list)),
      m_chosen(std::make_unique<ChosenMachines>(*this, core, m_machines, m_list)),
      m_detail(core),
      m_about(core)
{
    m_askPath = []
    {
        return QFileDialog::getSaveFileName(nullptr, tr("Export (readable only by you)"),
                                            QStringLiteral("machines.csv"), QStringLiteral("CSV (*.csv)"));
    };

    connect(core->client(), &QtFleetClient::machinesChanged, this, &MachinesDesk::refresh);
    connect(core->client(), &QtFleetClient::connectionChanged, this, &MachinesDesk::changed);

    const auto onConnectionChanged = [this](bool on)
    {
        if (on)
        {
            backAgain();
        }
    };

    connect(core->client(), &QtFleetClient::connectionChanged, this, onConnectionChanged);

    const auto onMachinesTouched = [this]
    {
        if (!m_detail.machine().isEmpty())
        {
            m_detail.ask();
        }
    };

    connect(core->calls(), &ServerCalls::touched, this, onMachinesTouched);
    connect(core->session(), &SessionController::changed, this, &MachinesDesk::changed);
    connect(core->session(), &SessionController::changed, this, &MachinesDesk::chosenChanged);
    connect(&m_list, &MachineList::chosenChanged, this, &MachinesDesk::follow);
    connect(&m_list, &MachineList::countChanged, this, &MachinesDesk::changed);

    auto names = [core](const QStringList& tags)
    {
        return core->sorting()->labels(tags);
    };

    m_machines.setTagNames(std::move(names));
    connect(core->sorting(), &FleetSorting::changed, this, &MachinesDesk::sortingChanged);

    const auto selected = [this]
    {
        return m_list.chosen();
    };

    core->setSelectedMachines(selected);
}

void MachinesDesk::refresh()
{
    m_got = true;
    gather();
    m_machines.update(m_core->client()->machines());
    follow();

    if (m_condition->asks())
    {
        m_condition->judge();
    }

    emit changed();
}

// The machines may be as they were, and then nothing else asks again for what failed meanwhile.
void MachinesDesk::backAgain()
{
    m_condition->backAgain();

    if (!m_detail.stale().isEmpty())
    {
        m_detail.ask();
    }
}

// Values have other names, and a smart group another condition, or either is gone.
void MachinesDesk::sortingChanged()
{
    gather();
    m_machines.named();
    emit m_detail.changed();

    if (m_core->sorting()->known())
    {
        m_categories->dropGone();
        m_condition->sortingChanged();
    }

    m_categories->apply();
    emit filtered();
    emit changed();
}

void MachinesDesk::empty()
{
    m_got = false;
    m_groups.clear();
    m_tags.clear();
    m_machines.update({});
    emit changed();
}

// One machine chosen: its details. Several, or none: nobody's.
void MachinesDesk::follow()
{
    const QStringList ids = m_list.chosen();

    m_detail.show(ids.size() == 1 ? machine(ids.first()) : QJsonObject());
    emit chosenChanged();
}

int MachinesDesk::state() const
{
    if (m_machines.rowCount() > 0)
    {
        return m_list.count() > 0 ? Shown : m_condition->searching() ? Searching : NoMatch;
    }

    if (!m_core->client()->configured() || m_core->session()->ended())
    {
        return SignedOut;
    }

    if (!problem().isEmpty())
    {
        return Failed;
    }

    return m_got ? Empty : Loading;
}

void MachinesDesk::setSearch(const QString& s)
{
    if (s == m_search)
    {
        return;
    }

    m_search = s;
    m_list.setText(s);
    emit filtered();
}

void MachinesDesk::setStatus(const QString& s)
{
    if (s == m_status)
    {
        return;
    }

    m_status = s;
    m_list.setAttention(s == QLatin1String(kAttention));
    m_list.setPresence(s == QLatin1String(kAttention) ? QString() : s);
    emit filtered();
}

void MachinesDesk::setGroup(const QString& g)
{
    if (g == m_group)
    {
        return;
    }

    m_group = g;
    m_list.setGroup(g);
    emit filtered();
}

void MachinesDesk::setTag(const QString& t)
{
    if (t == m_tag)
    {
        return;
    }

    m_tag = t;
    m_list.setTag(t);
    emit filtered();
}

// What the lists of filters offer.
void MachinesDesk::gather()
{
    m_groups = PushPlanner::groups(m_core->client()->machines());
    m_tags = MachinesModel::tagsOf(m_core->client()->machines());

    const auto isCategoryValue = [this](const QString& t)
    {
        return m_core->sorting()->isValue(t);
    };

    m_tags.removeIf(isCategoryValue); // a category's values have a filter of their own
}

QVariantList MachinesDesk::filters() const
{
    QVariantList out;

    const auto on = [&](const char* key, const QString& text)
    {
        out << QVariantMap
        {
            {
                "key",
                QLatin1String(key)
            },
            {
                "text",
                text
            }
        };
    };

    if (!m_status.isEmpty())
    {
        on("status", m_status == QLatin1String(kAttention) ? tr("Needs attention") : m_status);
    }

    if (!m_group.isEmpty())
    {
        on("group", tr("Group: %1").arg(m_group));
    }

    if (!m_tag.isEmpty())
    {
        on("tag", tr("Tag: %1").arg(m_tag));
    }

    for (const QString& category : m_categories->values().keys())
    {
        on(("category:" + category.toUtf8()).constData(), m_categories->text(category));
    }

    if (const auto* found = m_core->sorting()->groups().find(smartGroup().toStdString()))
    {
        on("smart", tr("Smart group: %1").arg(QString::fromStdString(found->name)));
    }

    if (!condition().isEmpty())
    {
        on("condition", condition());
    }

    return out;
}

void MachinesDesk::clearFilter(const QString& key)
{
    if (key == u"status")
    {
        setStatus({});
    }

    if (key == u"group")
    {
        setGroup({});
    }

    if (key == u"tag")
    {
        setTag({});
    }

    if (key.startsWith(u"category:"))
    {
        setValue(key.mid(9), {});
    }

    if (key == u"smart")
    {
        setSmartGroup({});
    }

    if (key == u"condition")
    {
        find({}, true);
    }
}

void MachinesDesk::clearFilters()
{
    setSearch({});

    for (const char* key : { "status", "group", "tag", "smart", "condition" })
    {
        clearFilter(QLatin1String(key));
    }

    for (const QString& category : m_categories->values().keys())
    {
        setValue(category, {});
    }
}

QVariantMap MachinesDesk::completions(const QString& before) const
{
    const fleet::Completion completion = fleet::RuleCompletion::inCondition(before.toStdString());

    return { { "items", QtText::fromStd(completion.items) }, { "prefix", completion.prefixLength } };
}

void MachinesDesk::sortBy(int column)
{
    const bool same = column == sortColumn();

    m_list.sort(column, same && !descending() ? Qt::DescendingOrder : Qt::AscendingOrder);
    emit sorted();
}

void MachinesDesk::open(const QString& id)
{
    if (m_list.rowOf(id) < 0)
    {
        clearFilters();
    }

    m_list.choose(id);
}

void MachinesDesk::showOnly(const QString& status)
{
    clearFilters();
    setStatus(status);
}

QString MachinesDesk::whyNot() const
{
    return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator");
}

void MachinesDesk::send()
{
    if (chosen() > 0 && m_core->operatorOrSay())
    {
        m_core->openPush(fleet::CommandAction::Install, {}, m_list.chosen());
    }
}

void MachinesDesk::runScript()
{
    if (chosen() > 0 && m_core->operatorOrSay())
    {
        m_core->scriptDesk()->open(m_list.chosen());
    }
}

void MachinesDesk::wake()
{
    if (asleep() > 0)
    {
        m_core->orders()->askHowToWake(m_chosen->sleepers());
    }
}

void MachinesDesk::editAbout()
{
    if (chosen() > 0 && m_core->operatorOrSay())
    {
        m_about.begin(m_list.chosen());
    }
}

void MachinesDesk::terminal()
{
    if (!m_detail.machine().isEmpty())
    {
        m_core->openTerminal(m_detail.machine(), m_detail.name());
    }
}

void MachinesDesk::manage()
{
    if (!m_detail.machine().isEmpty())
    {
        m_core->openManage(m_detail.machine(), m_detail.name());
    }
}

void MachinesDesk::files()
{
    if (!m_detail.machine().isEmpty())
    {
        m_core->openFiles(m_detail.machine(), m_detail.name());
    }
}

void MachinesDesk::desktop()
{
    if (!m_detail.machine().isEmpty())
    {
        m_core->openDesktop(m_detail.machine(), m_detail.name());
    }
}

QVariantList MachinesDesk::results() const
{
    QVariantList out;

    for (const auto& s : m_core->resultsDesk()->shared(m_list.chosen()))
    {
        out << QVariantMap
        {
            {
                "command",
                s.command
            },
            {
                "text",
                s.title
            }
        };
    }

    return out;
}

void MachinesDesk::showResults(const QString& command)
{
    m_core->resultsDesk()->open({ command }, m_list.chosen());
}

void MachinesDesk::askToForget()
{
    if (chosen() == 0 || !whyNotForget().isEmpty())
    {
        return;
    }

    m_forgetting = m_list.chosen();

    const QString all = ServerCalls::forgetQuestion(m_chosen->names(m_forgetting));
    const QString title = tr("Forget %1?").arg(chosenText());

    emit forgetAsked(title, all.startsWith(title) ? all.mid(title.size()).trimmed() : all);
}

void MachinesDesk::forget()
{
    m_core->calls()->forget(std::exchange(m_forgetting, {}));
}

void MachinesDesk::exportCsv()
{
    QJsonArray shown;

    for (int i = 0; i < m_list.count(); ++i)
    {
        shown << m_machines.machineAt(m_list.mapToSource(m_list.index(i, 0)).row());
    }

    const std::string csv = results::FleetCsv::machines(QtJson::fromQt(shown)); // as shown when it was asked for
    if (const QString path = m_askPath(); !path.isEmpty())
    {
        m_core->saveCsv(path, csv);
    }
}

void MachinesDesk::saveView(QSettings& to) const
{
    const std::pair<const char*, QVariant> all[] =
    {
        {
            "sort",
            sortColumn()
        },
        {
            "descending",
            descending()
        },
        {
            "search",
            m_search
        },
        {
            "status",
            m_status
        },
        {
            "group",
            m_group
        },
        {
            "tag",
            m_tag
        },
        {
            "condition",
            condition()
        },
        {
            "values",
            values()
        },
        {
            "smart",
            smartGroup()
        }
    };

    for (const auto& [key, value] : all)
    {
        to.setValue(QStringLiteral("console/machines/") + QLatin1String(key), value);
    }
}

void MachinesDesk::restoreView(const QSettings& from)
{
    const auto was = [&](const char* key)
    {
        return from.value(QStringLiteral("console/machines/") + QLatin1String(key));
    };

    m_list.sort(std::clamp(was("sort").toInt(), 0, MachinesModel::ColumnCount - 1),
                was("descending").toBool() ? Qt::DescendingOrder : Qt::AscendingOrder);
    setSearch(was("search").toString());
    setStatus(was("status").toString());
    setGroup(was("group").toString());
    setTag(was("tag").toString());
    m_categories->setValues(was("values").toMap());
    m_condition->restore(was("condition").toString(), was("smart").toString());
    emit sorted();
}

QString MachinesDesk::problem() const
{
    return m_core->client()->problem();
}

MachinesDesk::~MachinesDesk() = default;

QVariantList MachinesDesk::categories() const
{
    return m_categories->categories();
}

QVariantMap MachinesDesk::values() const
{
    return m_categories->values();
}

QVariantList MachinesDesk::smartGroups() const
{
    return m_categories->smartGroups();
}

QString MachinesDesk::smartGroup() const
{
    return m_condition->smartGroup();
}

void MachinesDesk::setSmartGroup(const QString& id)
{
    m_condition->setSmartGroup(id);
}

QString MachinesDesk::condition() const
{
    return m_condition->typed();
}

QString MachinesDesk::found() const
{
    return m_condition->found();
}

bool MachinesDesk::wrong() const
{
    return m_condition->wrong();
}

bool MachinesDesk::stale() const
{
    return m_condition->stale();
}

void MachinesDesk::find(const QString& condition, bool now)
{
    m_condition->find(condition, now);
}

void MachinesDesk::again()
{
    m_condition->judge();
}

QString MachinesDesk::chosenText() const
{
    return m_chosen->text();
}

QVariantList MachinesDesk::chosenBy() const
{
    return m_chosen->byPresence();
}

int MachinesDesk::asleep() const
{
    return int(m_chosen->sleepers().size());
}

QString MachinesDesk::wakeText() const
{
    return m_chosen->wakeText();
}

QString MachinesDesk::whyNotForget() const
{
    return m_chosen->whyNotForget();
}

QString MachinesDesk::whyNotOne(fleet::CommandAction a) const
{
    return m_chosen->whyNotOne(a);
}

void MachinesDesk::setValue(const QString& category, const QString& tag)
{
    if (m_categories->set(category, tag))
    {
        emit filtered();
    }
}

} // namespace updraft::fleet_ui
