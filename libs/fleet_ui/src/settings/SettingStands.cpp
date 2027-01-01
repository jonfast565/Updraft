#include "SettingStands.h"

#include "../Plain.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_ui/MachineSettingsDesk.h"
#include "updraft/model/SystemState.h"
#include "updraft/model/SystemWords.h"
#include "updraft/ui_style/Theme.h"

#include <QJsonArray>

#include <algorithm>
#include <map>
#include <string_view>
#include <utility>

namespace updraft::fleet_ui
{

using base::Json;
using ui_style::Tone;

SettingStands::SettingStands(ConsoleCore* core, const FleetSettings& source)
    : m_core(core),
      m_source(source),
      m_rows({ "text", "line", "tone", "machine" })
{}

void SettingStands::show(const Place& place, const std::string& path)
{
    const auto stands = of(place, path);
    const bool one = place.scope == u"machine";
    QList<QVariantMap> rows = entries(stands, one);
    QList<QVariantMap> others = one ? QList<QVariantMap>() : machines(stands);

    shorten(&rows, QStringLiteral("more"));
    shorten(&others, QStringLiteral("more machines"));
    m_rows.put(rows + others);
}

bool SettingStands::covers(const Place& place, const QJsonObject& m)
{
    if (place.scope == u"fleet")
    {
        return true;
    }

    if (place.scope == u"machine")
    {
        return m.value(u"id").toString() == place.name;
    }

    if (place.scope == u"machines")
    {
        return FleetSettings::machinesOf(place).contains(m.value(u"id").toString());
    }

    const QJsonArray among =
        m.value(place.scope == u"group" ? u"host_groups" : u"tags").toArray(); // a category's value is a tag

    return among.contains(place.name);
}

std::vector<SettingStands::Stand> SettingStands::of(const Place& place, const std::string& path) const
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
        if (!states.empty() && covers(place, v.toObject()))
        {
            all.push_back({ id, std::move(states) });
        }
    }

    return all;
}

bool SettingStands::asleep(const Place& place, const SettingsSchema::Entry& e, const Json& here,
                           const Json& everyone) const
{
    const std::string kApply = "system.apply";

    if (!std::string_view(e.path).starts_with("system.") || e.path == kApply)
    {
        return false;
    }

    const Json own = SettingsSchema::at(here, kApply);
    const Json wide = place.scope == u"machine" ? m_source.machine()["settings"][kApply]["value"]
                                                : SettingsSchema::at(everyone, kApply);
    const std::string& now = (own.isNull() ? wide : own).asString();

    return now.empty() || now == "off";
}

QString SettingStands::note(const Place& place, const std::string& path) const
{
    const auto all = of(place, path);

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

    return place.scope == u"machine" ? Plain::q(SystemWords::sum(all.front().states))
                                     : MachineSettingsDesk::tr("Not in place on %1 of %2").arg(not_).arg(all.size());
}

int SettingStands::tone(bool wrong, bool fine)
{
    return int(wrong ? Tone::Warning : fine ? Tone::Success : Tone::Neutral);
}

QList<QVariantMap> SettingStands::entries(const std::vector<Stand>& stands, bool one)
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

    QList<QVariantMap> rows;

    for (const auto& [id, by] : counts)
    {
        const bool wrong = std::ranges::any_of(by, isWrong);
        const std::string line = one ? SystemWords::line(stands.front().states.at(id)) : SystemWords::tally(by);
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
                tone(wrong, by.size() == 1 && by.contains(Is::InPlace))
            },
            {
                "machine",
                QString()
            }
        };
    }

    return rows;
}

QList<QVariantMap> SettingStands::machines(const std::vector<Stand>& stands) const
{
    QList<QVariantMap> rows;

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
                tone(true, false)
            },
            {
                "machine",
                stand.machine
            }
        };
    }

    return rows;
}

void SettingStands::shorten(QList<QVariantMap>* rows, const QString& key)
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
            MachineSettingsDesk::tr("and %1 more").arg(more)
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

} // namespace updraft::fleet_ui
