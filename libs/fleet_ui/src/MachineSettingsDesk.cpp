#include "updraft/fleet_ui/MachineSettingsDesk.h"

#include "updraft/console_core/ConsoleCore.h"

#include "Plain.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/console_core/ServerCalls.h"
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/keys/MachineDesk.h"
#include "updraft/model/SystemWords.h"
#include "updraft/settings/SettingShape.h"
#include "updraft/settings_ui/SettingName.h"

#include <QPointer>

#include <algorithm>
#include <map>

namespace updraft::fleet_ui
{

using base::Json;
using ui_style::Tone;
using Entry = SettingsSchema::Entry;
using Part = SettingsSchema::Part;
using settings_ui::SettingName;

namespace
{

QString machines(int n)
{
    return n == 1 ? MachineSettingsDesk::tr("1 machine") : MachineSettingsDesk::tr("%1 machines").arg(n);
}

}

MachineSettingsDesk::MachineSettingsDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_source(core->client()),
      m_places({ "group", "text", "line" }),
      m_rows({ "group", "text", "value", "from", "note", "own", "byPerson" }),
      m_offers({ "text", "line" }),
      m_approving({ "text", "value", "line" }),
      m_stands({ "text", "line", "tone", "machine" }),
      m_live(core->client())
{
    connect(&m_source, &FleetSettings::changed, this, &MachineSettingsDesk::loaded);
    connect(&m_source, &FleetSettings::changed, &m_live, &LiveTimer::answered);
    connect(&m_source, &FleetSettings::statesChanged, this, &MachineSettingsDesk::showSettings);
    connect(&m_source, &FleetSettings::machineLoaded, this, &MachineSettingsDesk::showSettings);
    connect(&m_source, &FleetSettings::said, core, &ConsoleCore::showNotice);

    const auto names = [this]
    {
        showPlaces();
        showOffers();
        showSettings();
    };

    connect(core->client(), &QtFleetClient::machinesChanged, this, names);
    connect(core->sorting(), &FleetSorting::changed, this, names);
    connect(core->joinDesk(), &JoinDesk::changed, this, names);

    const auto onChanged = [this]
    {
        askServer();
        emit changed();
    };

    connect(core->session(), &SessionController::changed, this, onChanged);

    const auto onConnectionChanged = [this](bool ok)
    {
        if (ok)
        {
            askServer();
        }

        emit changed();
    };

    connect(core->client(), &QtFleetClient::connectionChanged, this, onConnectionChanged);
    m_live.setTopics({ QStringLiteral("settings"), QStringLiteral("machines") });
    m_live.setInterval(15000);
    connect(&m_live, &LiveTimer::timeout, this, &MachineSettingsDesk::askServer);
    names();
}

QString MachineSettingsDesk::roleWhy() const
{
    const RoleGate* gate = m_core->session()->gate();

    return gate->may("operator") ? QString() : gate->why("operator");
}

void MachineSettingsDesk::askServer()
{
    if (!m_core->client()->connected() || !roleWhy().isEmpty())
    {
        return;
    }

    m_live.asked();
    m_source.load(FleetSettings::By::Timer);
}

void MachineSettingsDesk::setShown(bool shown)
{
    if (shown == m_live.isActive())
    {
        return;
    }

    if (!shown)
    {
        return m_live.stop();
    }

    m_live.start();
    askServer();
}

void MachineSettingsDesk::empty()
{
    m_form.close();
    dropApproving();
    m_place = {};
    m_search.clear();
    m_chosen.clear();
    m_onlySet = false;
    m_source.empty();
}

void MachineSettingsDesk::loaded()
{
    showPlaces();
    showSettings();

    if (m_place.scope == u"machine" && m_source.problem().isEmpty() && m_source.known())
    {
        m_source.loadMachine(m_place.name, FleetSettings::By::Timer);
    }
}

int MachineSettingsDesk::state() const
{
    if (!roleWhy().isEmpty())
    {
        return NotAllowed;
    }

    if (m_source.known())
    {
        return Shown;
    }

    return m_source.problem().isEmpty() ? Loading : Failed;
}

QString MachineSettingsDesk::title() const
{
    static const QHash<int, QString> titles
    {
        {
            Loading,
            tr("Loading")
        },
        {
            Failed,
            tr("The settings can't be loaded")
        },
        {
            NotAllowed,
            tr("Not for your role")
        }
    };

    return titles.value(state());
}

QString MachineSettingsDesk::words() const
{
    return state() == NotAllowed ? roleWhy() : state() == Failed ? m_source.problem() : QString();
}

QString MachineSettingsDesk::nameOf(const Place& p) const
{
    if (p.scope == u"fleet")
    {
        return tr("All machines");
    }

    if (p.scope == u"category")
    {
        return m_core->sorting()->isValue(p.name) ? m_core->sorting()->label(p.name) : p.name;
    }

    return p.scope == u"group" ? tr("Group %1").arg(p.name) : m_core->joinDesk()->nameOf(p.name);
}

int MachineSettingsDesk::machinesOf(const Place& p) const
{
    if (p.scope == u"machine")
    {
        return 1;
    }

    if (p.scope == u"category")
    {
        return m_core->sorting()->machines(p.name);
    }

    const QJsonArray all = m_core->client()->machines();

    if (p.scope == u"fleet")
    {
        return int(all.size());
    }

    const auto matches = [&](const QJsonValue& m)
    {
        return m.toObject().value(u"host_groups").toArray().contains(p.name);
    };

    return int(std::ranges::count_if(all, matches));
}

QString MachineSettingsDesk::reach() const
{
    return m_place.scope == u"machine" ? QString() : machines(machinesOf(m_place));
}

// In the order they apply, and the one being looked at even when nothing is set for it yet.
void MachineSettingsDesk::showPlaces()
{
    static const std::vector<std::pair<QString, QString>> scopes
    {
        {
            QStringLiteral("fleet"),
            tr("Everyone")
        },
        {
            QStringLiteral("category"),
            tr("Categories")
        },
        {
            QStringLiteral("group"),
            tr("Groups")
        },
        {
            QStringLiteral("machine"),
            tr("Single machines")
        }
    };

    QList<QVariantMap> rows;

    for (const auto& [scope, title] : scopes)
    {
        for (const Place& place : placesOf(scope))
        {
            rows << placeRow(place, title);
        }
    }

    m_places.put(rows);
    emit changed();
}

std::vector<MachineSettingsDesk::Place> MachineSettingsDesk::placesOf(const QString& scope) const
{
    std::vector<Place> places;

    for (const auto& layer : m_source.layers())
    {
        if (layer.place.scope == scope)
        {
            places.push_back(layer.place);
        }
    }

    const bool here = m_place.scope == scope || (scope == u"fleet" && places.empty());
    if (const Place looked = m_place.scope == scope ? m_place : Place{};
        here && std::ranges::find(places, looked) == places.end())
    {
        places.push_back(looked);
    }

    return places;
}

QVariantMap MachineSettingsDesk::placeRow(const Place& place, const QString& title) const
{
    const int count = int(SettingsSchema::in(m_source.settingsOf(place)).size());
    return QVariantMap
    {
        { "key", keyOf(place) },
        { "group", title },
        { "text", place.scope == u"group" ? place.name : nameOf(place) },
        {
            "line", count == 0   ? tr("Nothing set")
                    : count == 1 ? tr("1 setting")
                                 : tr("%1 settings").arg(count)
        }
    };
}

void MachineSettingsDesk::open(const Place& p)
{
    if (p == m_place)
    {
        return;
    }

    m_place = p;

    if (p.scope == u"machine")
    {
        m_source.loadMachine(p.name);
    }

    showPlaces();
    showSettings();
}

void MachineSettingsDesk::propose(const QString& machine, const QString& path, const Json& value)
{
    open({ QStringLiteral("machine"), machine });
    setSearch({});
    setOnlySet(false);
    choose(path);

    const Entry* entry = SettingsSchema::find(path.toStdString());

    if (!entry || !whyNotSet().isEmpty())
    {
        return;
    }

    auto err = [this, entry](const QString& why)
    {
        if (!why.isEmpty())
        {
            return m_core->showNotice(why, Tone::Danger);
        }

        if (entry->part == Part::Protected)
        {
            askToApprove();
        }
        else
        {
            m_core->showNotice(tr("Saved. The machine gets it with its next report."), Tone::Success);
        }
    };

    m_source.set(m_place, path, value, std::move(err));
}

void MachineSettingsDesk::move(int by)
{
    if (by < 0 ? !canUp() : !canDown())
    {
        return;
    }

    QStringList groups = m_source.groups();

    groups.move(groupAt(), groupAt() + (by < 0 ? -1 : 1));
    m_source.setOrder(groups);
}

void MachineSettingsDesk::offer()
{
    m_offerSearch.clear();
    showOffers();
    emit offerWanted();
}

void MachineSettingsDesk::setOfferKind(int kind)
{
    if (kind == m_offerKind || kind < Categories || kind > Machines)
    {
        return;
    }

    m_offerKind = kind;
    showOffers();
}

void MachineSettingsDesk::setOfferSearch(const QString& search)
{
    if (search == m_offerSearch)
    {
        return;
    }

    m_offerSearch = search;
    showOffers();
}

void MachineSettingsDesk::showOffers()
{
    Offers found;

    if (m_offerKind == Categories)
    {
        offerCategories(&found);
    }

    if (m_offerKind == Groups)
    {
        offerGroups(&found);
    }

    if (m_offerKind == Machines)
    {
        offerMachines(&found);
    }

    QList<QVariantMap> rows;

    for (const auto& [key, row] : found)
    {
        rows << row;
    }

    const auto isBefore = [](const QVariantMap& a, const QVariantMap& b)
    {
        return a["text"].toString().localeAwareCompare(b["text"].toString()) < 0;
    };

    std::ranges::stable_sort(rows, isBefore);
    m_offers.put(rows);
    emit offered();
}

void MachineSettingsDesk::addOffer(Offers* found, const Place& place, const QString& text, const QString& line) const
{
    if (!(text + u' ' + place.name).contains(m_offerSearch.trimmed(), Qt::CaseInsensitive))
    {
        return;
    }

    (*found)[keyOf(place)] =
    {
        {
            "key",
            keyOf(place)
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
}

void MachineSettingsDesk::offerCategories(Offers* found) const
{
    for (const auto& category : m_core->sorting()->categories().all())
    {
        for (const auto& value : category.values)
        {
            const Place place
            {
                QStringLiteral("category"),
                Plain::q(category.tag(value))
            };

            addOffer(found, place, nameOf(place), machines(machinesOf(place)));
        }
    }
}

void MachineSettingsDesk::offerGroups(Offers* found) const
{
    for (const QString& group : reportedGroups())
    {
        const Place place
        {
            QStringLiteral("group"),
            group
        };

        addOffer(found, place, place.name, machines(machinesOf(place)));
    }
}

void MachineSettingsDesk::offerMachines(Offers* found) const
{
    for (const QJsonValue& machine : m_core->client()->machines())
    {
        const Place place
        {
            QStringLiteral("machine"),
            machine.toObject().value(u"id").toString()
        };

        addOffer(found, place, nameOf(place), place.name);
    }

    for (const auto& joined : m_core->joinDesk()->machines())
    {
        const Place place
        {
            QStringLiteral("machine"),
            Plain::q(joined.machine)
        };

        addOffer(found, place, nameOf(place), place.name);
    }
}

QString MachineSettingsDesk::noOffer() const
{
    if (m_offers.count() > 0)
    {
        return {};
    }

    if (!m_offerSearch.trimmed().isEmpty())
    {
        return tr("Nothing fits.");
    }

    static const QStringList none
    {
        tr("No category has values yet. Categories are made on the Software page."),
        tr("No machine has reported a group yet."), tr("No machine has reported or joined yet.")
    };

    return none[m_offerKind];
}

QString MachineSettingsDesk::valueText(const Entry& e, const Json& v)
{
    const auto* shape = v.isNull() ? nullptr : settings::SettingShape::of(e.path);

    return shape ? Plain::q(shape->summary(v)) : SettingName::value(e, v);
}

QString MachineSettingsDesk::fromText(const QString& from) const
{
    if (from == u"fleet")
    {
        return tr("All machines");
    }

    if (from == u"machine")
    {
        return tr("This machine");
    }

    if (from.startsWith(u"category "))
    {
        return nameOf({ QStringLiteral("category"), from.mid(9) });
    }

    return from.startsWith(u"group ") ? nameOf({ QStringLiteral("group"), from.mid(6) }) : from;
}

// What the machine has by the server's reckoning, for a machine; for a wider place what is set there, or else for all
// machines.
QVariantMap MachineSettingsDesk::rowOf(const Entry& e, const Json& here, const Json& everyone) const
{
    const auto words = SettingName::of(e.path);
    const QString path = QString::fromLatin1(e.path);
    const bool one = m_place.scope == u"machine";
    const Json& effect = m_source.machine()["settings"][e.path];
    const Json own = SettingsSchema::at(here, e.path);
    Json value = own;
    QString from = own.isNull() ? QString() : one ? tr("This machine") : nameOf(m_place);

    if (own.isNull() && one && effect.isObject())
    {
        value = effect["value"];
        from = fromText(Plain::q(effect["from"].asString()));
    }

    if (const Json all = SettingsSchema::at(everyone, e.path); own.isNull() && !one && !all.isNull())
    {
        value = all;
        from = tr("All machines");
    }

    const QString note = one ? FleetSettings::noteFor(m_source.machine(), path) : QString();
    const bool tells = !note.isEmpty() && (!value.isNull() || note == u"Locked there");
    const QString stands = tells || value.isNull()     ? QString()
                           : asleep(e, here, everyone) ? tr("“These settings” is off")
                                                       : standNote(e.path);
    return
    {
        { "key", path },
        { "group", words.section },
        { "text", words.name },
        { "value", valueText(e, value) },
        { "from", from },
        { "note", tells ? note : stands },
        { "own", !own.isNull() },
        { "byPerson", e.part == Part::Protected }
    };
}

void MachineSettingsDesk::showSettings()
{
    const Json here = m_source.settingsOf(m_place);
    const Json everyone = m_source.settingsOf({});
    const QString wanted = m_search.trimmed();
    std::vector<QString> sections; // in the order the table names them, each once
    std::map<QString, QList<QVariantMap>> by;

    for (const Entry& e : SettingsSchema::entries())
    {
        if (e.part == Part::Software)
        {
            continue; // assigned on the Software page
        }

        const QVariantMap row = rowOf(e, here, everyone);
        const QString section = row["group"].toString();

        if (!(section + u' ' + row["text"].toString() + u' ' + row["key"].toString())
                 .contains(wanted, Qt::CaseInsensitive))
        {
            continue;
        }

        if (m_onlySet && row["value"].toString().isEmpty() && row["note"].toString().isEmpty())
        {
            continue;
        }

        if (!by.contains(section))
        {
            sections.push_back(section);
        }

        by[section] << row;
    }

    QList<QVariantMap> rows;

    for (const QString& s : sections)
    {
        rows += by[s];
    }

    m_rows.put(rows);

    if (m_rows.rowOf(m_chosen) < 0)
    {
        m_chosen.clear();
    }

    showStands();
    emit changed();
}

bool MachineSettingsDesk::covers(const QJsonObject& m) const
{
    if (m_place.scope == u"fleet")
    {
        return true;
    }

    if (m_place.scope == u"machine")
    {
        return m.value(u"id").toString() == m_place.name;
    }

    const QJsonArray among =
        m.value(m_place.scope == u"group" ? u"host_groups" : u"tags").toArray(); // a category's value is a tag

    return among.contains(m_place.name);
}

std::vector<MachineSettingsDesk::Stand> MachineSettingsDesk::standsOf(const std::string& path) const
{
    std::vector<Stand> all;

    if (!path.starts_with("system."))
    {
        return all;
    }

    for (const QJsonValue& v : m_core->client()->machines())
    {
        const QString id = v.toObject().value(u"id").toString();
        auto states = SystemReport::below(m_source.statesOf(id), path);
        if (!states.empty() && covers(v.toObject()))
        {
            all.push_back({ id, std::move(states) });
        }
    }

    return all;
}

// A setting of the operating system, while nothing says that they are kept: it does nothing.
bool MachineSettingsDesk::asleep(const Entry& e, const Json& here, const Json& everyone) const
{
    const std::string kApply = "system.apply";

    if (!std::string_view(e.path).starts_with("system.") || e.path == kApply)
    {
        return false;
    }

    const Json own = SettingsSchema::at(here, kApply);
    const Json wide = m_place.scope == u"machine" ? m_source.machine()["settings"][kApply]["value"]
                                                  : SettingsSchema::at(everyone, kApply);
    const std::string& now = (own.isNull() ? wide : own).asString();

    return now.empty() || now == "off";
}

QString MachineSettingsDesk::standNote(const std::string& path) const
{
    const auto all = standsOf(path);

    const auto fine = [](const Stand& s)
    {
        const auto matches = [](const auto& one)
        {
            return one.second.is == SystemState::Is::InPlace;
        };

        return std::ranges::all_of(s.states, matches);
    };

    const auto hasProblem = [&](const Stand& s)
    {
        return !fine(s);
    };

    const auto not_ = std::ranges::count_if(all, hasProblem);

    if (not_ == 0)
    {
        return {};
    }

    return m_place.scope == u"machine" ? Plain::q(SystemWords::sum(all.front().states))
                                       : tr("Not in place on %1 of %2").arg(not_).arg(all.size());
}

// Each entry with how many machines have it, then the first machines where it should be otherwise.
void MachineSettingsDesk::showStands()
{
    const auto stands = standsOf(m_chosen.toStdString());
    QList<QVariantMap> rows = entryStands(stands);
    QList<QVariantMap> machines = machineStands(stands);

    shorten(&rows, QStringLiteral("more"));
    shorten(&machines, QStringLiteral("more machines"));
    m_stands.put(rows + machines);
}

int MachineSettingsDesk::standTone(bool wrong, bool fine)
{
    return int(wrong ? Tone::Warning : fine ? Tone::Success : Tone::Neutral);
}

QList<QVariantMap> MachineSettingsDesk::entryStands(const std::vector<Stand>& stands) const
{
    using Is = SystemState::Is;
    std::map<std::string, std::map<Is, int>> counts;

    for (const Stand& stand : stands)
    {
        for (const auto& [id, state] : stand.states)
        {
            ++counts[id][state.is];
        }
    }

    const auto isWrong = [](const auto& count)
    {
        return SystemWords::wrong(count.first);
    };

    const bool isMachine = m_place.scope == u"machine";
    QList<QVariantMap> rows;

    for (const auto& [id, by] : counts)
    {
        const bool wrong = std::ranges::any_of(by, isWrong);
        const std::string line = isMachine ? SystemWords::line(stands.front().states.at(id)) : SystemWords::tally(by);
        rows << QVariantMap
        {
            {
                "key",
                Plain::q(id)
            },
            {
                "text",
                Plain::q(SystemWords::name(id))
            },
            {
                "line",
                Plain::q(line)
            },
            {
                "tone",
                standTone(wrong, by.size() == 1 && by.contains(Is::InPlace))
            },
            {
                "machine",
                QString()
            }
        };
    }

    return rows;
}

QList<QVariantMap> MachineSettingsDesk::machineStands(const std::vector<Stand>& stands) const
{
    QList<QVariantMap> rows;

    if (m_place.scope == u"machine")
    {
        return rows;
    }

    const auto isWrong = [](const auto& entry)
    {
        return SystemWords::wrong(entry.second.is);
    };

    for (const Stand& stand : stands)
    {
        const auto bad = std::ranges::find_if(stand.states, isWrong);

        if (bad == stand.states.end())
        {
            continue;
        }

        const std::string what = stand.states.size() > 1 ? SystemWords::shortName(bad->first) + ": " : "";
        rows << QVariantMap
        {
            {
                "key",
                stand.machine
            },
            {
                "text",
                m_core->joinDesk()->nameOf(stand.machine)
            },
            {
                "line",
                Plain::q(what + SystemWords::line(bad->second))
            },
            {
                "tone",
                standTone(true, false)
            },
            {
                "machine",
                stand.machine
            }
        };
    }

    return rows;
}

void MachineSettingsDesk::shorten(QList<QVariantMap>* rows, const QString& key)
{
    constexpr int kMost = 6;
    const auto more = rows->size() - kMost;

    if (more <= 0)
    {
        return;
    }

    rows->resize(kMost);

    *rows << QVariantMap
    {
        {
            "key",
            key
        },
        {
            "text",
            tr("and %1 more").arg(more)
        },
        {
            "line",
            QString()
        },
        {
            "tone",
            int(Tone::Neutral)
        },
        {
            "machine",
            QString()
        }
    };
}

void MachineSettingsDesk::setSearch(const QString& search)
{
    if (search == m_search)
    {
        return;
    }

    m_search = search;
    showSettings();
}

void MachineSettingsDesk::setOnlySet(bool on)
{
    if (on == m_onlySet)
    {
        return;
    }

    m_onlySet = on;
    showSettings();
}

void MachineSettingsDesk::choose(const QString& path)
{
    if (path == m_chosen || m_rows.rowOf(path) < 0)
    {
        return;
    }

    m_chosen = path;
    showStands();
    emit changed();
}

QString MachineSettingsDesk::standing() const
{
    return m_place.scope == u"machine" && m_source.machine().isObject() ? FleetSettings::stateOf(m_source.machine())
                                                                        : QString();
}

int MachineSettingsDesk::standingTone() const
{
    const QString now = standing();

    if (now.startsWith(u"Not kept"))
    {
        return int(Tone::Danger);
    }

    return int(now == u"In force" ? Tone::Success : now == u"Waiting for approval" ? Tone::Warning : Tone::Neutral);
}

QString MachineSettingsDesk::whyNotChange() const
{
    if (const QString why = whyNotSet(); !why.isEmpty())
    {
        return why;
    }

    if (m_chosen.isEmpty())
    {
        return tr("Choose a setting.");
    }

    if (m_chosen == u"categories")
    {
        return tr("Categories are not a setting. Set them with the machine's tags.");
    }

    const bool wide = m_place.scope == u"group" || m_place.scope == u"category";

    return wide && m_chosen == u"host_groups" ? tr("Set a machine's groups on the machine itself, or for all machines.")
                                              : QString();
}

QString MachineSettingsDesk::whyNotClear() const
{
    if (const QString why = whyNotSet(); !why.isEmpty())
    {
        return why;
    }

    return !m_chosen.isEmpty() && SettingsSchema::at(m_source.settingsOf(m_place), m_chosen.toStdString()).isNull()
               ? tr("It is not set here.")
           : m_chosen.isEmpty() ? tr("Choose a setting.")
                                : QString();
}

void MachineSettingsDesk::change()
{
    const Entry* setting = entry();

    if (!setting || !whyNotChange().isEmpty())
    {
        return;
    }

    const QStringList groups = m_chosen == u"host_groups" ? reportedGroups() : QStringList();
    const QString where = reach().isEmpty() ? name() : tr("%1 (%2)").arg(name(), reach());

    const auto set = [this, place = m_place, path = m_chosen](const Json& value)
    {
        const auto answer = [this](const QString& why)
        {
            m_form.answer(why);
        };

        m_source.set(place, path, value, answer);
    };

    m_form.begin(*setting, SettingsSchema::at(m_source.settingsOf(m_place), setting->path), where, groups, set);

    if (setting->type != SettingsSchema::Type::Object)
    {
        return;
    }

    auto offerFacts = [this, self = QPointer(this), path = m_chosen](const QJsonArray& all)
    {
        if (self && path == m_chosen)
        {
            offerKnown(all);
        }
    };

    m_core->calls()->loadFacts(std::move(offerFacts));
}

QStringList MachineSettingsDesk::reportedGroups() const
{
    QStringList groups;

    for (const QJsonValue& machine : m_core->client()->machines())
    {
        for (const QJsonValue& group : machine.toObject().value(u"host_groups").toArray())
        {
            groups << group.toString();
        }
    }

    groups.removeDuplicates();
    return groups;
}

// What the machines have already is chosen, not typed.
void MachineSettingsDesk::offerKnown(const QJsonArray& machines)
{
    if (m_chosen == u"products")
    {
        const QStringList packages = PushPlanner::factKeys(machines, QStringLiteral("package."),
                                                           { QStringLiteral(".version"), QStringLiteral(".state") });

        m_form.know(
        {
            { QStringLiteral("name"), PushPlanner::products(machines) },
            { QStringLiteral("package.name"), packages },
            { QStringLiteral("channel"), channelsOf(machines) }
        });
    }

    if (m_chosen != u"nearby" || m_place.scope != u"machine")
    {
        return;
    }

    QStringList addresses;

    for (const QJsonValue& machine : machines)
    {
        if (machine[u"id"].toString() != m_place.name)
        {
            continue;
        }

        for (const QJsonValue& address : machine[u"computer"][u"addresses"].toArray())
        {
            addresses << address.toString();
        }
    }

    m_form.know({ { QStringLiteral("serve.bind"), addresses } });
}

QStringList MachineSettingsDesk::channelsOf(const QJsonArray& machines)
{
    QStringList channels;

    for (const QJsonValue& machine : machines)
    {
        for (const QJsonValue& product : machine[u"products"].toArray())
        {
            channels << product[u"channel"].toString();
        }
    }

    channels.removeAll(QString()); // a product without one
    channels.removeDuplicates();
    return channels;
}

void MachineSettingsDesk::clear()
{
    if (!entry() || !whyNotClear().isEmpty() || !m_ask)
    {
        return;
    }

    const auto words = SettingName::of(entry()->path);

    const auto clearSetting = [this, place = m_place, path = m_chosen]
    {
        m_source.set(place, path, Json());
    };

    m_ask(
    {
        tr("Clear “%1: %2”?").arg(words.section, words.name),
        tr("For %1. Other settings or the machine's own file then apply.")
            .arg(reach().isEmpty() ? name() : tr("%1 (%2)").arg(name(), reach())),
        tr("Clear")
    },
          clearSetting);
}

QList<QVariantMap> MachineSettingsDesk::describe(const FleetSettings::Waiting& all,
                                                 const keys::MachineDesk::Names& names)
{
    std::map<std::pair<QString, QString>, std::vector<std::string>> changes;
    FleetSettings::Waiting software;

    for (const auto& waiting : all)
    {
        if (waiting.file.part == Part::Software)
        {
            software.push_back(waiting);
            continue;
        }

        for (const auto& change : changesOf(waiting))
        {
            changes[change].push_back(waiting.file.machine);
        }
    }

    QList<QVariantMap> rows;

    for (const auto& [what, on] : changes)
    {
        const QString line =
            tr("%1: %2").arg(machines(int(on.size())), Plain::text(keys::MachineDesk::list(on, names)));
        rows << QVariantMap
        {
            {
                "key",
                what.first + u'\n' + what.second
            },
            {
                "text",
                what.first
            },
            {
                "value",
                what.second
            },
            {
                "line",
                line
            }
        };
    }

    for (const std::string& line : keys::MachineDesk::describe(software, names))
    {
        rows << QVariantMap
        {
            {
                "key",
                Plain::q(line)
            },
            {
                "text",
                tr("Software")
            },
            {
                "value",
                Plain::text(line)
            },
            {
                "line",
                QString()
            }
        };
    }

    return rows;
}

std::vector<std::pair<QString, QString>> MachineSettingsDesk::changesOf(const keys::MachineDesk::Waiting& waiting)
{
    std::vector<std::pair<QString, QString>> changes;

    for (const Entry& setting : SettingsSchema::entries())
    {
        if (setting.part != waiting.file.part)
        {
            continue;
        }

        // `before` is only the server's word, so what stays is told too
        const Json now = SettingsSchema::at(waiting.file.settings, setting.path);
        const bool gone = now.isNull() && !SettingsSchema::at(waiting.before, setting.path).isNull();

        if (now.isNull() && !gone)
        {
            continue;
        }

        const auto words = SettingName::of(setting.path);

        changes.emplace_back(QStringLiteral("%1: %2").arg(words.section, words.name),
                             gone ? tr("Back to the machine's own") : Plain::lines(now).join(u'\n'));
    }

    return changes;
}

void MachineSettingsDesk::askToApprove()
{
    if (!roleWhy().isEmpty())
    {
        return;
    }

    auto done = [this, turn = ++m_turn](const FleetSettings::Waiting& all, const QString& why)
    {
        if (turn != m_turn)
        {
            return;
        }

        if (!why.isEmpty())
        {
            return m_core->showNotice(why, Tone::Danger);
        }

        if (all.empty())
        {
            m_core->showNotice(tr("Nothing waits for approval."), Tone::Neutral);
            return m_source.load();
        }

        m_toApprove = all;

        const auto names = [this](const std::string& m)
        {
            return m_core->joinDesk()->nameOf(Plain::q(m)).toStdString();
        };

        m_approving.put(describe(all, names));
        emit approveWanted();
    };

    m_source.loadWaiting(std::move(done));
}

QString MachineSettingsDesk::approveDoubt() const
{
    std::vector<std::string> ids;

    for (const auto& w : m_toApprove)
    {
        if (std::ranges::find(ids, w.file.machine) == ids.end())
        {
            ids.push_back(w.file.machine);
        }
    }

    return m_core->joinDesk()->doubts(ids);
}

QString MachineSettingsDesk::approveRest() const
{
    QStringList out;

    const auto names = [this](const std::string& m)
    {
        return m_core->joinDesk()->nameOf(Plain::q(m)).toStdString();
    };

    for (const std::string& line : keys::MachineDesk::rest(m_toApprove, names))
    {
        out << Plain::text(line);
    }

    return out.join(u'\n');
}

void MachineSettingsDesk::approve()
{
    const FleetSettings::Waiting all = m_toApprove;

    dropApproving();

    if (!all.empty() && roleWhy().isEmpty())
    {
        m_source.approve(all);
    }
}

void MachineSettingsDesk::dropApproving()
{
    ++m_turn;
    m_toApprove.clear();
    m_approving.put({});
    emit approveDone();
}

QString MachineSettingsDesk::whyNotSet() const
{
    return m_core->sorting()->whyNotApprove();
}

} // namespace updraft::fleet_ui
