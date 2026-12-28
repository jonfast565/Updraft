#include "updraft/settings/OwnSettings.h"

#include "FleetActions.h"
#include "updraft/base/Crypto.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/SettingsEdit.h"
#include "updraft/settings/SettingWords.h"

#include <algorithm>

namespace updraft::settings
{

using base::Json;
using Do = SettingsEdit::Do;

std::string OwnSettings::version(const Json& own)
{
    Json seen = Json().set("locks", own["locks"]);

    for (const SettingsSchema::Entry* e : LocalSettings::all())
    {
        if (Json shown = LocalSettings::shown(e->path, SettingsSchema::at(own, e->path)); !shown.isNull())
        {
            seen.set(e->path, std::move(shown));
        }
    }

    return base::Crypto::sha256Hex(seen.dump());
}

std::vector<std::string> OwnSettings::differences(const Json& before, const Json& after)
{
    std::vector<std::string> all;

    for (const auto* e : LocalSettings::all())
    {
        if (SettingsSchema::at(before, e->path) == SettingsSchema::at(after, e->path))
        {
            continue;
        }

        const auto name = SettingWords::of(e->path);

        all.push_back(name.section + ": " + name.name);
    }

    if (before["locks"] != after["locks"])
    {
        all.emplace_back("what is kept from the fleet");
    }

    return all;
}

std::vector<std::string> OwnSettings::without(const std::vector<std::string>& locks, const std::string& path)
{
    std::vector<std::string> out;

    const auto add = [&out](const std::string& lock)
    {
        if (std::find(out.begin(), out.end(), lock) == out.end())
        {
            out.push_back(lock);
        }
    };

    for (const std::string& lock : locks)
    {
        if (lock == path)
        {
            continue;
        }

        if (!SettingsSchema::locked(path, { lock }))
        {
            add(lock);
            continue;
        }

        for (const std::string& other : othersUnder(lock, path))
        {
            add(other);
        }
    }

    return out;
}

std::vector<std::string> OwnSettings::othersUnder(const std::string& lock, const std::string& path)
{
    std::vector<std::string> others;

    for (const auto* entry : LocalSettings::all())
    {
        if (path != entry->path && SettingsSchema::find(entry->path) && SettingsSchema::locked(entry->path, { lock }))
        {
            others.emplace_back(entry->path);
        }
    }

    return others;
}

std::string OwnSettings::relock(Json* own, const SettingsEdit& edit)
{
    std::string why;
    std::vector<std::string> locks = SettingsKeeper::locksOf(*own, &why);

    if (!why.empty())
    {
        return why;
    }

    for (const auto& c : edit.changes)
    {
        if (c.what == Do::GiveBack)
        {
            locks = without(locks, c.path);
        }

        if (c.what == Do::Keep && !SettingsSchema::locked(c.path, locks))
        {
            locks.push_back(c.path);
        }
    }

    Json list = Json::Array{};

    for (const std::string& l : locks)
    {
        list.push(l);
    }

    if (locks.empty())
    {
        own->erase("locks");
    }
    else
    {
        own->set("locks", std::move(list));
    }

    return {};
}

std::string OwnSettings::change(Json* own, const Json& fleet, const SettingsEdit& edit, SettingsFor whom)
{
    if (const std::string why = relock(own, edit); !why.empty())
    {
        return why;
    }

    std::string why;
    const auto locks = SettingsKeeper::locksOf(*own, &why);
    for (const auto& wanted : edit.changes)
    {
        if (FleetActions::aboutFleet(wanted.what))
        {
            continue;
        }

        const auto* local = LocalSettings::find(wanted.path);
        if (wanted.path == "assigned" || (local && *local->fixed))
        {
            return "'" + wanted.path + "' can't be changed here";
        }

        // It would be written, and nothing would happen: say so instead.
        if (!SettingsSchema::at(fleet, wanted.path).isNull() && !SettingsSchema::locked(wanted.path, locks))
        {
            return "the fleet decides '" + wanted.path + "': keep an own value first";
        }

        Json value;

        if (wanted.what == Do::Set && !storedValue(*own, wanted, whom, &value, &why))
        {
            return why;
        }

        SettingsSchema::set(own, wanted.path, std::move(value));
    }

    return {};
}

bool OwnSettings::storedValue(const Json& own, const SettingsEdit::Change& wanted, SettingsFor whom, Json* value,
                              std::string* why)
{
    if (const std::string wrong = LocalSettings::problem(wanted.path, wanted.value, whom); !wrong.empty())
    {
        *why = wrong;

        return false;
    }

    *value = LocalSettings::stored(wanted.path, wanted.value, SettingsSchema::at(own, wanted.path), why);

    return why->empty();
}

std::optional<std::string> OwnSettings::apply(std::string_view text, const SettingsKeeper& fleet,
                                              const SettingsEdit& edit, const Reader& reader, std::string* why)
{
    std::string reason;
    const auto before = Json::parse(text, &reason);

    const auto fail = [&](const std::string& r)
    {
        *why = r;

        return std::nullopt;
    };

    if (!before || !before->isObject())
    {
        return fail("the settings file can't be read: " + (reason.empty() ? std::string("it is no object") : reason));
    }

    if (version(*before) != edit.base)
    {
        return fail("the settings were changed meanwhile: look at them again");
    }

    Json own = *before;

    if (reason = change(&own, fleet.over(Json::Object{}), edit, reader.whom); !reason.empty())
    {
        return fail(reason);
    }

    std::string ignored;

    // Alone too: when the fleet's settings have to be taken back, it is all there is. What was wrong with it before is
    // not this edit's fault.
    if (!reader.parses(own, &reason) && reader.parses(*before, &ignored))
    {
        return fail(reason);
    }

    if (!reader.parses(reader.over ? reader.over(own) : fleet.over(own), &reason))
    {
        return fail(reason);
    }

    return own.dump(2) + "\n";
}

} // namespace updraft::settings
