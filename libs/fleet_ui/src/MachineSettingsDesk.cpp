#include "updraft/fleet_ui/MachineSettingsDesk.h"

#include "updraft/fleet_ui/PushPlanner.h"
#include "updraft/settings/SettingShape.h"
#include "updraft/settings_ui/SettingName.h"
#include "updraft/keys/MachineDesk.h"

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

QString q(const std::string& s)
{
    return QString::fromStdString(s);
}

QString machines(int n)
{
    return n == 1 ? MachineSettingsDesk::tr("1 machine") : MachineSettingsDesk::tr("%1 machines").arg(n);
}

// An approved value, part by part. Characters that don't show or turn the line around are named instead of drawn.
class Plain
{
public:
    static QString text(const std::string& s)
    {
        QString out;

        const QString whole = q(s);
        for (const char32_t c : whole.toUcs4())
        {
            out += hidden(c) ? QStringLiteral("⟨U+%1⟩").arg(uint(c), 4, 16, QChar(u'0')).toUpper()
                             : QString::fromUcs4(&c, 1);
        }

        const bool bare = !out.isEmpty() && out == out.trimmed() && !looksOther(out);
        return bare ? out : u'“' + out + u'”';
    }

    static QStringList lines(const Json& v, const QString& name = {})
    {
        const auto named = [&](const QString& value)
        {
            return QStringList{ name.isEmpty() ? value : QStringLiteral("%1: %2").arg(name, value) };
        };

        if (v.isObject() && v.size() > 0)
        {
            QStringList out;

            for (const auto& [key, one] : v.object())
            {
                out += lines(one, name.isEmpty() ? text(key) : name + QStringLiteral(" › ") + text(key));
            }

            return out;
        }

        if (v.isArray() && v.size() > 0)
        {
            QStringList out;

            for (std::size_t i = 0; i < v.size(); ++i)
            {
                out += lines(v[i],
                             name.isEmpty() ? QString::number(i + 1) : QStringLiteral("%1 › %2").arg(name).arg(i + 1));
            }

            return out;
        }

        if (v.isString())
        {
            return named(text(v.asString()));
        }

        if (v.isBool())
        {
            return named(v.asBool() ? MachineSettingsDesk::tr("On") : MachineSettingsDesk::tr("Off"));
        }

        return named(v.isNumber() ? q(v.dump()) : MachineSettingsDesk::tr("nothing"));
    }

private:
    static bool hidden(char32_t c)
    {
        if (c == U' ')
        {
            return false;
        }

        const auto kind = QChar::category(c);
        return kind == QChar::Other_Control || kind == QChar::Other_Format || kind == QChar::Other_PrivateUse ||
               kind == QChar::Other_NotAssigned || QChar::isSpace(c) || kind == QChar::Mark_NonSpacing ||
               kind == QChar::Mark_Enclosing;
    }

    static bool looksOther(const QString& s)
    {
        bool number = false;
        s.toDouble(&number);
        return number || s.contains(QStringLiteral("⟨U+")) || s == MachineSettingsDesk::tr("On") ||
               s == MachineSettingsDesk::tr("Off") || s == MachineSettingsDesk::tr("nothing");
    }
};

} // namespace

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
    connect(core->session(), &SessionController::changed, this,
            [this]
            {
                askServer();
                emit changed();
            });
    connect(core->client(), &QtFleetClient::connectionChanged, this,
            [this](bool ok)
            {
                if (ok)
                {
                    askServer();
                }

                emit changed();
            });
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

// ---- for whom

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

    return int(std::count_if(all.begin(), all.end(),
                             [&](const QJsonValue& m)
                             {
                                 return m.toObject().value(u"host_groups").toArray().contains(p.name);
                             }));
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
        std::vector<Place> some;

        for (const auto& l : m_source.layers())
        {
            if (l.place.scope == scope)
            {
                some.push_back(l.place);
            }
        }

        const bool here = m_place.scope == scope || (scope == u"fleet" && some.empty());
        if (const Place one = m_place.scope == scope ? m_place : Place{};
            here && std::find(some.begin(), some.end(), one) == some.end())
        {
            some.push_back(one);
        }

        for (const Place& p : some)
        {
            const int n = int(SettingsSchema::in(m_source.settingsOf(p)).size());
            rows << QVariantMap
            {
                {
                    "key",
                    keyOf(p)
                },
                {
                    "group",
                    title
                },
                {
                    "text",
                    p.scope == u"group" ? p.name : nameOf(p)
                },
                {
                    "line",
                    n == 0   ? tr("Nothing set")
                    : n == 1 ? tr("1 setting")
                             : tr("%1 settings").arg(n)
                }
            };
        }
    }

    m_places.put(rows);
    emit changed();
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
    const Entry* e = SettingsSchema::find(path.toStdString());

    if (!e || !whyNotSet().isEmpty())
    {
        return;
    }

    m_source.set(m_place, path, value,
                 [this, e](const QString& why)
                 {
                     if (!why.isEmpty())
                     {
                         return m_core->showNotice(why, Tone::Danger);
                     }

                     if (e->part == Part::Protected)
                     {
                         askToApprove();
                     }
                     else
                     {
                         m_core->showNotice(tr("Saved. The machine gets it with its next report."), Tone::Success);
                     }
                 });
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
    std::map<QString, QVariantMap> found; // by key, each once
    const auto add = [&](const Place& p, const QString& text, const QString& line)
    {
        if ((text + u' ' + p.name).contains(m_offerSearch.trimmed(), Qt::CaseInsensitive))
        {
            found[keyOf(p)] =
            {
                {
                    "key",
                    keyOf(p)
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
    };

    if (m_offerKind == Categories)
    {
        for (const auto& c : m_core->sorting()->categories().all())
        {
            for (const auto& v : c.values)
            {
                const Place p
                {
                    QStringLiteral("category"),
                    q(c.tag(v))
                };

                add(p, nameOf(p), machines(machinesOf(p)));
            }
        }
    }

    for (const QJsonValue& v : m_core->client()->machines())
    {
        const QJsonObject m = v.toObject();

        const Place one
        {
            QStringLiteral("machine"),
            m.value(u"id").toString()
        };

        if (m_offerKind == Machines)
        {
            add(one, nameOf(one), one.name);
        }

        if (m_offerKind == Groups)
        {
            for (const QJsonValue& g : m.value(u"host_groups").toArray())
            {
                const Place p
                {
                    QStringLiteral("group"),
                    g.toString()
                };

                if (!found.contains(keyOf(p)))
                {
                    add(p, p.name, machines(machinesOf(p)));
                }
            }
        }
    }

    if (m_offerKind == Machines)
    {
        for (const auto& m : m_core->joinDesk()->machines())
        {
            const Place p
            {
                QStringLiteral("machine"),
                q(m.machine)
            };

            add(p, nameOf(p), p.name);
        }
    }

    QList<QVariantMap> rows;

    for (const auto& [key, row] : found)
    {
        rows << row;
    }

    std::stable_sort(rows.begin(), rows.end(),
                     [](const QVariantMap& a, const QVariantMap& b)
                     {
                         return a["text"].toString().localeAwareCompare(b["text"].toString()) < 0;
                     });
    m_offers.put(rows);
    emit offered();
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

// ---- the settings of that place

QString MachineSettingsDesk::valueText(const Entry& e, const Json& v)
{
    const auto* shape = v.isNull() ? nullptr : settings::SettingShape::of(e.path);
    return shape ? q(shape->summary(v)) : SettingName::value(e, v);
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

// What the machine has by the server's reckoning, for a machine; for a wider place what is set there, or else for all machines.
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
        from = fromText(q(effect["from"].asString()));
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
    const Json here = m_source.settingsOf(m_place), everyone = m_source.settingsOf({});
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

// ---- how those of the operating system stand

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

    const Json own = SettingsSchema::at(here, kApply), wide = m_place.scope == u"machine"
                                                                  ? m_source.machine()["settings"][kApply]["value"]
                                                                  : SettingsSchema::at(everyone, kApply);
    const std::string& now = (own.isNull() ? wide : own).asString();
    return now.empty() || now == "off";
}

QString MachineSettingsDesk::standNote(const std::string& path) const
{
    const auto all = standsOf(path);
    const auto fine = [](const Stand& s)
    {
        return std::all_of(s.states.begin(), s.states.end(),
                           [](const auto& one)
                           {
                               return one.second.is == SystemState::Is::InPlace;
                           });
    };

    const auto not_ = std::count_if(all.begin(), all.end(),
                                    [&](const Stand& s)
                                    {
                                        return !fine(s);
                                    });

    if (not_ == 0)
    {
        return {};
    }

    return m_place.scope == u"machine" ? q(SystemWords::sum(all.front().states))
                                       : tr("Not in place on %1 of %2").arg(not_).arg(all.size());
}

// Each entry with how many machines have it, then the first machines where it should be otherwise.
void MachineSettingsDesk::showStands()
{
    constexpr int kMost = 6;
    using Is = SystemState::Is;
    const auto toneOf = [](bool wrong, bool fine)
    {
        return int(wrong ? Tone::Warning : fine ? Tone::Success : Tone::Neutral);
    };

    const auto all = standsOf(m_chosen.toStdString());
    const bool one = m_place.scope == u"machine";
    QList<QVariantMap> rows, machines;
    std::map<std::string, std::map<Is, int>> counts;

    for (const Stand& s : all)
    {
        for (const auto& [id, state] : s.states)
        {
            ++counts[id][state.is];
        }
    }

    for (const auto& [id, by] : counts)
    {
        const bool wrong = std::any_of(by.begin(), by.end(),
                                       [](const auto& n)
                                       {
                                           return SystemWords::wrong(n.first);
                                       });
        const std::string line = one ? SystemWords::line(all.front().states.at(id)) : SystemWords::tally(by);
        rows << QVariantMap
        {
            {
                "key",
                q(id)
            },
            {
                "text",
                q(SystemWords::name(id))
            },
            {
                "line",
                q(line)
            },
            {
                "tone",
                toneOf(wrong, by.size() == 1 && by.contains(Is::InPlace))
            },
            {
                "machine",
                QString()
            }
        };
    }

    for (const Stand& s : all)
    {
        const auto bad = std::find_if(s.states.begin(), s.states.end(),
                                      [](const auto& x)
                                      {
                                          return SystemWords::wrong(x.second.is);
                                      });

        if (one || bad == s.states.end())
        {
            continue;
        }

        const std::string what = s.states.size() > 1 ? SystemWords::shortName(bad->first) + ": " : "";
        machines << QVariantMap
        {
            {
                "key",
                s.machine
            },
            {
                "text",
                m_core->joinDesk()->nameOf(s.machine)
            },
            {
                "line",
                q(what + SystemWords::line(bad->second))
            },
            {
                "tone",
                toneOf(true, false)
            },
            {
                "machine",
                s.machine
            }
        };
    }

    for (QList<QVariantMap>* some : { &rows, &machines })
    {
        const auto more = some->size() - kMost;

        if (more <= 0)
        {
            continue;
        }

        some->resize(kMost);

        *some << QVariantMap
        {
            {
                "key",
                some == &rows ? "more" : "more machines"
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

    m_stands.put(rows + machines);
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
    const Entry* e = entry();

    if (!e || !whyNotChange().isEmpty())
    {
        return;
    }

    QStringList groups;

    if (m_chosen == u"host_groups")
    {
        for (const QJsonValue& m : m_core->client()->machines())
        {
            for (const QJsonValue& g : m.toObject().value(u"host_groups").toArray())
            {
                if (!groups.contains(g.toString()))
                {
                    groups << g.toString();
                }
            }
        }
    }

    const QString where = reach().isEmpty() ? name() : tr("%1 (%2)").arg(name(), reach());
    m_form.begin(*e, SettingsSchema::at(m_source.settingsOf(m_place), e->path), where, groups,
                 [this, place = m_place, path = m_chosen](const Json& value)
                 {
                     m_source.set(place, path, value,
                                  [this](const QString& why)
                                  {
                                      m_form.answer(why);
                                  });
                 });

    if (e->type == SettingsSchema::Type::Object)
    {
        m_core->loadFacts(
            [this, self = QPointer(this), path = m_chosen](const QJsonArray& all)
            {
                if (self && path == m_chosen)
                {
                    offerKnown(all);
                }
            });
    }
}

// What the machines have already is chosen, not typed.
void MachineSettingsDesk::offerKnown(const QJsonArray& machines)
{
    const QStringList packages = PushPlanner::factKeys(machines, QStringLiteral("package."),
                                                       { QStringLiteral(".version"), QStringLiteral(".state") });
    if (m_chosen == u"products")
    {
        QStringList channels;

        for (const QJsonValue& m : machines)
        {
            for (const QJsonValue& p : m[u"products"].toArray())
            {
                if (const QString c = p[u"channel"].toString(); !c.isEmpty() && !channels.contains(c))
                {
                    channels << c;
                }
            }
        }

        m_form.know(
        {
            { QStringLiteral("name"), PushPlanner::products(machines) },
            { QStringLiteral("package.name"), packages },
            { QStringLiteral("channel"), channels }
        });
    }

    if (m_chosen != u"nearby" || m_place.scope != u"machine")
    {
        return;
    }

    QStringList addresses;

    for (const QJsonValue& m : machines)
    {
        if (m[u"id"].toString() == m_place.name)
        {
            for (const QJsonValue& a : m[u"computer"][u"addresses"].toArray())
            {
                addresses << a.toString();
            }
        }
    }

    m_form.know({ { QStringLiteral("serve.bind"), addresses } });
}

void MachineSettingsDesk::clear()
{
    if (!entry() || !whyNotClear().isEmpty() || !m_ask)
    {
        return;
    }

    const auto words = SettingName::of(entry()->path);
    m_ask(
    {
        tr("Clear “%1: %2”?").arg(words.section, words.name),
        tr("For %1. Other settings or the machine's own file then apply.")
            .arg(reach().isEmpty() ? name() : tr("%1 (%2)").arg(name(), reach())),
        tr("Clear")
    },
          [this, place = m_place, path = m_chosen]
          {
              m_source.set(place, path, Json());
          });
}

// ---- a person's signature

QList<QVariantMap> MachineSettingsDesk::describe(const FleetSettings::Waiting& all,
                                                 const keys::MachineDesk::Names& names)
{
    std::map<std::pair<QString, QString>, std::vector<std::string>> changes;
    FleetSettings::Waiting software;

    for (const auto& w : all)
    {
        if (w.file.part == Part::Software)
        {
            software.push_back(w);
            continue;
        }

        for (const Entry& e : SettingsSchema::entries())
        {
            if (e.part != w.file.part)
            {
                continue;
            }

            const auto words = SettingName::of(e.path);
            const Json now = SettingsSchema::at(
                w.file.settings, e.path); // `before` is only the server's word, so what stays is told too
            const bool gone = now.isNull() && !SettingsSchema::at(w.before, e.path).isNull();
            if (!now.isNull() || gone)
            {
                changes[
                {
                    QStringLiteral("%1: %2").arg(words.section, words.name),
                    gone ? tr("Back to the machine's own") : Plain::lines(now).join(u'\n')
                }]
                    .push_back(w.file.machine);
            }
        }
    }

    QList<QVariantMap> rows;

    for (const auto& [what, on] : changes)
    {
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
                tr("%1: %2").arg(machines(int(on.size())),
                                 Plain::text(keys::MachineDesk::list(on, names)))
            }
        };
    }

    for (const std::string& line : keys::MachineDesk::describe(software, names))
    {
        rows << QVariantMap
        {
            {
                "key",
                q(line)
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

void MachineSettingsDesk::askToApprove()
{
    if (!roleWhy().isEmpty())
    {
        return;
    }

    m_source.loadWaiting(
        [this, turn = ++m_turn](const FleetSettings::Waiting& all, const QString& why)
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
            m_approving.put(describe(all,
                                     [this](const std::string& m)
                                     {
                                         return m_core->joinDesk()->nameOf(q(m)).toStdString();
                                     }));
            emit approveWanted();
        });
}

QString MachineSettingsDesk::approveDoubt() const
{
    std::vector<std::string> ids;

    for (const auto& w : m_toApprove)
    {
        if (std::find(ids.begin(), ids.end(), w.file.machine) == ids.end())
        {
            ids.push_back(w.file.machine);
        }
    }

    return m_core->joinDesk()->doubts(ids);
}

QString MachineSettingsDesk::approveRest() const
{
    QStringList out;

    for (const std::string& line : keys::MachineDesk::rest(m_toApprove,
                                                           [this](const std::string& m)
                                                           {
                                                               return m_core->joinDesk()->nameOf(q(m)).toStdString();
                                                           }))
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

} // namespace updraft::fleet_ui
