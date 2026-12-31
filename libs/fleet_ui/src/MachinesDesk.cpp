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
#include "updraft/fleet_ui/AsOf.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/results/FleetCsv.h"
#include "updraft/rule_lang/Completion.h"
#include "updraft/rule_lang/RuleCompletion.h"
#include "updraft/rule_lang/RuleLanguage.h"
#include "updraft/session_ui/MachineLimits.h"

#include <QFileDialog>

#include <algorithm>

namespace updraft::fleet_ui
{

namespace
{

const QString kNotSet = QStringLiteral("-");

}

MachinesDesk::MachinesDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_list(&m_machines),
      m_detail(core),
      m_about(core)
{
    m_askPath = []
    {
        return QFileDialog::getSaveFileName(nullptr, tr("Export (readable only by you)"),
                                            QStringLiteral("machines.csv"), QStringLiteral("CSV (*.csv)"));
    };

    m_typing.setSingleShot(true);
    m_typing.setInterval(400);
    connect(&m_typing, &QTimer::timeout, this, &MachinesDesk::judge);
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

    if (!m_where.isEmpty())
    {
        judge();
    }

    emit changed();
}

// The machines may be as they were, and then nothing else asks again for what failed meanwhile.
void MachinesDesk::backAgain()
{
    if (m_wrong && !m_where.isEmpty())
    {
        judge();
    }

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

    if (const auto* sorting = m_core->sorting(); sorting->known())
    {
        dropGoneValues();

        if (!m_smart.isEmpty() && !sorting->groups().find(m_smart.toStdString()))
        {
            m_smart.clear();
        }

        if (asked() != m_where && (!m_wrong || m_stale))
        {
            m_where.clear();
            judge();
        }
    }

    applyValues();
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
        return m_list.count() > 0 ? Shown : m_searching ? Searching : NoMatch;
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

QVariantList MachinesDesk::categories() const
{
    QVariantList out;

    for (const auto& c : m_core->sorting()->categories().all())
    {
        if (c.values.empty())
        {
            continue;
        }

        QVariantList values
        {
            QVariantMap{ { "tag", QString() }, { "text", tr("Any") } },
            QVariantMap{ { "tag", kNotSet }, { "text", tr("Not set") } }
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

void MachinesDesk::setValue(const QString& category, const QString& tag)
{
    if (m_values.value(category).toString() == tag)
    {
        return;
    }

    if (tag.isEmpty())
    {
        m_values.remove(category);
    }
    else
    {
        m_values.insert(category, tag);
    }

    applyValues();
    emit filtered();
}

void MachinesDesk::dropGoneValues()
{
    const auto& all = m_core->sorting()->categories().all();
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

QStringList MachinesDesk::tagsOf(const QString& id) const
{
    QStringList tags;

    for (const auto& category : m_core->sorting()->categories().all())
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

void MachinesDesk::applyValues()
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

    m_list.setValues(all);
}

QVariantList MachinesDesk::smartGroups() const
{
    QVariantList out;

    for (const auto& g : m_core->sorting()->groups().all())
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

void MachinesDesk::setSmartGroup(const QString& id)
{
    if (id == m_smart)
    {
        return;
    }

    m_smart = id;
    m_where.clear();
    judge();
    emit filtered();
}

// Each on lines of its own: a condition may end in a comment.
QString MachinesDesk::asked() const
{
    const auto* group = m_core->sorting()->groups().find(m_smart.toStdString());
    const QString smart = group ? QString::fromStdString(group->where) : QString();

    if (smart.isEmpty() || m_typed.isEmpty())
    {
        return smart + m_typed;
    }

    return u'(' + smart + QStringLiteral("\n) and (") + m_typed + QStringLiteral("\n)");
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

    const auto& sorting = *m_core->sorting();

    for (auto it = m_values.cbegin(); it != m_values.cend(); ++it)
    {
        const auto* owner = sorting.categories().owner((it.key() + QStringLiteral(".x")).toStdString());
        const bool none = it.value().toString() == kNotSet;

        on(("category:" + it.key().toUtf8()).constData(),
           none ? tr("%1: Not set").arg(owner ? QString::fromStdString(owner->name) : it.key())
                : sorting.label(it.value().toString()));
    }

    if (const auto* found = sorting.groups().find(m_smart.toStdString()))
    {
        on("smart", tr("Smart group: %1").arg(QString::fromStdString(found->name)));
    }

    if (!m_typed.isEmpty())
    {
        on("condition", m_typed);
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

    for (const QString& category : m_values.keys())
    {
        setValue(category, {});
    }
}

void MachinesDesk::find(const QString& condition, bool now)
{
    const QString text = condition.simplified();

    if (text == m_typed)
    {
        return;
    }

    m_typed = text;
    m_where.clear();
    now ? judge() : m_typing.start();
    emit filtered();
}

void MachinesDesk::setFound(const QString& text, bool wrong, bool stale)
{
    m_stale = stale;
    m_found = text;
    m_wrong = wrong;
    emit filtered();
    emit changed();
}

// The server judges a condition. Until it has answered nothing is listed, so nothing can be chosen that it does not
// hold for.
void MachinesDesk::judge()
{
    m_typing.stop();

    const bool again = !m_where.isEmpty();

    m_searching = false;

    if (m_typed.isEmpty() && m_smart.isEmpty())
    {
        m_list.setMatches(std::nullopt);
        return setFound({}, false);
    }

    if (const auto parsed = fleet::RuleLanguage::parseCondition(m_typed.toStdString());
        !m_typed.isEmpty() && !parsed.ok())
    {
        m_list.setMatches(QSet<QString>());
        return setFound(QString::fromStdString(parsed.problem()), true);
    }

    m_where = asked();

    if (!again)
    {
        m_foundAt = {};
        m_searching = true;
        m_list.setMatches(QSet<QString>());
        setFound(tr("Searching"), false);
    }

    if (m_where.isEmpty())
    {
        return; // a smart group from last time, which the server has not named yet
    }

    const auto onFound =
        [this, self = QPointer(this), where = m_where](const QString& problem, const QStringList& ids, int undetermined)
    {
        if (!self || where != m_where)
        {
            return; // another one was typed meanwhile
        }

        putFound(problem, ids, undetermined);
    };

    m_core->calls()->findMachines(m_where, onFound);
}

void MachinesDesk::putFound(const QString& problem, const QStringList& ids, int undetermined)
{
    m_searching = false;

    if (!problem.isEmpty() && m_foundAt.isValid())
    {
        return setFound(AsOf::text(m_foundAt), true, true);
    }

    m_list.setMatches(QSet<QString>(ids.begin(), ids.end()));

    if (!problem.isEmpty())
    {
        return setFound(problem, true);
    }

    m_foundAt = QDateTime::currentDateTimeUtc();

    const QString unknown = undetermined > 0 ? tr(", unknown for %1").arg(undetermined) : QString();

    setFound((ids.size() == 1 ? tr("Holds for 1 machine") : tr("Holds for %1 machines").arg(ids.size())) + unknown,
             false);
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

QStringList MachinesDesk::names(const QStringList& ids) const
{
    QStringList out;

    for (const QString& id : ids)
    {
        out << MachinesModel::displayName(machine(id));
    }

    return out;
}

QString MachinesDesk::chosenText() const
{
    return chosen() == 1 ? names(m_list.chosen()).first() : tr("%1 machines").arg(chosen());
}

QVariantList MachinesDesk::chosenBy() const
{
    QVariantList out;

    const QStringList ids = m_list.chosen();
    for (const char* presence : { "Online", "Stale", "Offline" })
    {
        const auto matches = [&](const QString& id)
        {
            return machine(id).value(u"presence").toString() == QLatin1String(presence);
        };

        const auto result = std::ranges::count_if(ids, matches);
        if (result > 0)
        {
            out << QVariantMap
            {
                {
                    "status",
                    QLatin1String(presence)
                },
                {
                    "tone",
                    int(MachinesModel::presenceTone(QLatin1String(presence)))
                },
                {
                    "machines",
                    int(result)
                }
            };
        }
    }

    return out;
}

QStringList MachinesDesk::sleepers() const
{
    QStringList out;

    for (const QString& id : m_list.chosen())
    {
        if (machine(id).value(u"presence").toString() != u"Online")
        {
            out << id;
        }
    }

    return out;
}

QString MachinesDesk::whyNot() const
{
    return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator");
}

QString MachinesDesk::whyNotOne(fleet::CommandAction a) const
{
    const QStringList ids = m_list.chosen();

    if (ids.size() != 1)
    {
        return tr("For one machine at a time.");
    }

    return whyNot().isEmpty() ? MachineLimits::why(machine(ids.first()), a) : whyNot();
}

QString MachinesDesk::whyNotForget() const
{
    if (const QString why = m_core->calls()->whyNotForget(); !why.isEmpty())
    {
        return why;
    }

    const QStringList ids = m_list.chosen();

    const auto matches = [this](const QString& id)
    {
        return machine(id).value(u"presence").toString() == u"Offline";
    };

    const bool gone = std::ranges::all_of(ids, matches);

    return gone ? QString() : tr("Only for machines that are offline.");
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

QString MachinesDesk::wakeText() const
{
    const int n = asleep();

    return (n == 0 || n == chosen() ? tr("Wake") : tr("Wake %1 of %2").arg(n).arg(chosen())) +
           (n > 1 ? QStringLiteral("…") : QString());
}

void MachinesDesk::wake()
{
    if (asleep() > 0)
    {
        m_core->orders()->askHowToWake(sleepers());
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

    const QString all = ServerCalls::forgetQuestion(names(m_forgetting));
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
            m_typed
        },
        {
            "values",
            m_values
        },
        {
            "smart",
            m_smart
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
    m_values = was("values").toMap();
    applyValues();
    m_typed = was("condition").toString();
    m_smart = was("smart").toString();

    if (!asked().isEmpty() || !m_smart.isEmpty())
    {
        judge();
    }

    emit sorted();
}

QString MachinesDesk::problem() const
{
    return m_core->client()->problem();
}

} // namespace updraft::fleet_ui
