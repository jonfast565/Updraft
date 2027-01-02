#include "updraft/fleet_ui/MachineSettingsDesk.h"

#include "updraft/console_core/ConsoleCore.h"

#include "Plain.h"
#include "settings/PlaceOffers.h"
#include "settings/SettingPlaces.h"
#include "settings/SettingsApproval.h"
#include "settings/SettingStands.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/console_core/ServerCalls.h"
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/keys/MachineDesk.h"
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

MachineSettingsDesk::MachineSettingsDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_source(core->client()),
      m_among(std::make_unique<SettingPlaces>(core)),
      m_offers(std::make_unique<PlaceOffers>(core, *m_among)),
      m_stands(std::make_unique<SettingStands>(core, m_source)),
      m_approval(std::make_unique<SettingsApproval>(core, m_source)),
      m_places({ "group", "text", "line" }),
      m_rows({ "group", "text", "value", "from", "note", "own", "byPerson" }),
      m_live(core->client())
{
    connect(m_approval.get(), &SettingsApproval::wanted, this, &MachineSettingsDesk::approveWanted);
    connect(m_approval.get(), &SettingsApproval::done, this, &MachineSettingsDesk::approveDone);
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
    m_approval->drop();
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

MachineSettingsDesk::~MachineSettingsDesk() = default;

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

QString MachineSettingsDesk::reach() const
{
    return !FleetSettings::machinesOf(m_place).isEmpty() ? QString()
                                                         : SettingPlaces::machines(m_among->machinesOf(m_place));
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
        },
        {
            QStringLiteral("machines"),
            tr("The chosen machines")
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
        { "key", SettingPlaces::keyOf(place) },
        { "group", title },
        { "text", place.scope == u"group" ? place.name : m_among->nameOf(place) },
        {
            "line", count == 0
                        ? place.scope == u"machines" ? tr("Nothing the same on all") : tr("Nothing set")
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
    m_offers->setSearch({});
    showOffers();
    emit offerWanted();
}

void MachineSettingsDesk::setOfferKind(int kind)
{
    if (m_offers->setKind(kind))
    {
        emit offered();
    }
}

void MachineSettingsDesk::setOfferSearch(const QString& search)
{
    if (m_offers->setSearch(search))
    {
        emit offered();
    }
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
        return m_among->nameOf({ QStringLiteral("category"), from.mid(9) });
    }

    return from.startsWith(u"group ") ? m_among->nameOf({ QStringLiteral("group"), from.mid(6) }) : from;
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
    QString from = own.isNull() ? QString() : one ? tr("This machine") : m_among->nameOf(m_place);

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

    if (m_source.differs(m_place, e.path))
    {
        from = tr("Not the same on all");
    }

    const QString note = one ? FleetSettings::noteFor(m_source.machine(), path) : QString();
    const bool tells = !note.isEmpty() && (!value.isNull() || note == u"Locked there");
    const QString stands = tells || value.isNull()                        ? QString()
                           : m_stands->asleep(m_place, e, here, everyone) ? tr("“These settings” is off")
                                                                          : m_stands->note(m_place, e.path);
    return
    {
        { "key", path },
        { "group", words.section },
        { "text", words.name },
        { "value", valueText(e, value) },
        { "from", from },
        { "note", tells ? note : stands },
        { "own", !own.isNull() || m_source.differs(m_place, e.path) },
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

    m_stands->show(m_place, m_chosen.toStdString());
    emit changed();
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
    m_stands->show(m_place, m_chosen.toStdString());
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

    return !m_chosen.isEmpty() && SettingsSchema::at(m_source.settingsOf(m_place), m_chosen.toStdString()).isNull() &&
                   !m_source.differs(m_place, m_chosen.toStdString())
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

    const QStringList groups = m_chosen == u"host_groups" ? m_among->reportedGroups() : QStringList();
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

    if (m_chosen == u"vms.pools")
    {
        m_form.know(
            {
                { QStringLiteral("template"), PushPlanner::factWords(machines, QStringLiteral("vms.templates")) },
                { QStringLiteral("network"), PushPlanner::factWords(machines, QStringLiteral("vms.networks")) }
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

void MachineSettingsDesk::showOffers()
{
    m_offers->show();
    emit offered();
}

RowsModel* MachineSettingsDesk::offers()
{
    return m_offers->rows();
}

int MachineSettingsDesk::offerKind() const
{
    return m_offers->kind();
}

QString MachineSettingsDesk::offerSearch() const
{
    return m_offers->search();
}

QString MachineSettingsDesk::noOffer() const
{
    return m_offers->none();
}

RowsModel* MachineSettingsDesk::stands()
{
    return m_stands->rows();
}

QString MachineSettingsDesk::place() const
{
    return SettingPlaces::keyOf(m_place);
}

void MachineSettingsDesk::setPlace(const QString& key)
{
    open(SettingPlaces::placeOf(key));
}

QString MachineSettingsDesk::name() const
{
    return m_among->nameOf(m_place);
}

RowsModel* MachineSettingsDesk::approving()
{
    return m_approval->rows();
}

QString MachineSettingsDesk::approveDoubt() const
{
    return m_approval->doubt();
}

QString MachineSettingsDesk::approveRest() const
{
    return m_approval->rest();
}

QList<QVariantMap> MachineSettingsDesk::describe(const FleetSettings::Waiting& all,
                                                 const keys::MachineDesk::Names& names)
{
    return SettingsApproval::describe(all, names);
}

void MachineSettingsDesk::askToApprove()
{
    if (roleWhy().isEmpty())
    {
        m_approval->ask();
    }
}

void MachineSettingsDesk::approve()
{
    m_approval->approve();
}

void MachineSettingsDesk::dropApproving()
{
    m_approval->drop();
}

QString MachineSettingsDesk::whyNotSet() const
{
    return m_core->sorting()->whyNotApprove();
}

} // namespace updraft::fleet_ui
