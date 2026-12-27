#include "updraft/settings/OwnSettings.h"

#include "updraft/base/Crypto.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/SettingWords.h"

#include <algorithm>
#include <iterator>
#include <set>

namespace updraft::settings
{

using base::Json;
using Do = SettingsEdit::Do;

namespace
{

struct Verb
{
    Do what;
    const char *name, *word;
};

const Verb kVerbs[] =
{
    {
        Do::Set,
        "set",
        "set"
    },
    {
        Do::Clear,
        "clear",
        "cleared"
    },
    {
        Do::Keep,
        "keep",
        "kept here"
    },
    {
        Do::GiveBack,
        "give-back",
        "given back to the fleet"
    }
};

const Verb& verb(Do what)
{
    return *std::find_if(std::begin(kVerbs), std::end(kVerbs),
                         [what](const Verb& v)
                         {
                             return v.what == what;
                         });
}

bool aboutFleet(Do what)
{
    return what == Do::Keep || what == Do::GiveBack;
}

}

std::string SettingsEdit::dump() const
{
    Json list = Json::Array{};

    for (const Change& c : changes)
    {
        Json o = Json().set("do", verb(c.what).name).set("path", c.path);

        if (c.what == Do::Set)
        {
            o.set("value", c.value);
        }

        list.push(std::move(o));
    }

    return Json().set("format", 1).set("base", base).set("changes", std::move(list)).dump();
}

std::optional<SettingsEdit> SettingsEdit::parse(std::string_view text, std::string* why)
{
    const auto fail = [why](const std::string& reason)
    {
        if (why)
        {
            *why = reason;
        }

        return std::nullopt;
    };

    if (text.size() > kMaxBytes)
    {
        return fail("the changes are too large");
    }

    std::string err;
    const auto o = Json::parse(text, &err, { 32, true });

    if (!o)
    {
        return fail("the changes can't be read: " + err);
    }

    if (!o->isObject() || (*o)["format"].integer() != 1 || !(*o)["base"].isString() || !(*o)["changes"].isArray())
    {
        return fail("these are no changes of settings");
    }

    SettingsEdit e;
    e.base = (*o)["base"].asString();

    std::set<std::pair<std::string, bool>> seen;
    for (const Json& one : (*o)["changes"].array())
    {
        const auto v = std::find_if(std::begin(kVerbs), std::end(kVerbs),
                                    [&](const Verb& known)
                                    {
                                        return one["do"].asString() == known.name;
                                    });

        if (v == std::end(kVerbs))
        {
            return fail("one of the changes says nothing to do");
        }

        const std::string& path = one["path"].asString();

        if (path == "declined" || (aboutFleet(v->what) ? !SettingsSchema::find(path) : !LocalSettings::any(path)))
        {
            return fail("there is no setting '" + path.substr(0, 80) + "'");
        }

        if (!seen.emplace(path, aboutFleet(v->what)).second)
        {
            return fail(path + " is changed twice");
        }

        if (v->what == Do::Set && one["value"].isNull())
        {
            return fail(path + " has no value");
        }

        e.changes.push_back({ v->what, path, v->what == Do::Set ? one["value"] : Json() });
    }

    if (e.changes.empty() || e.changes.size() > kMost)
    {
        return fail("there is nothing to change");
    }

    return e;
}

std::vector<std::string> SettingsEdit::words() const
{
    std::vector<std::string> all;

    for (const Change& c : changes)
    {
        const auto name = SettingWords::of(c.path);
        all.push_back(name.section + ": " + name.name + " " + verb(c.what).word);
    }

    return all;
}

std::string OwnSettings::version(const Json& own)
{
    Json seen = Json().set("locks", own["locks"]);

    for (const SettingsSchema::Entry* e : LocalSettings::all())
    {
        if (Json v = LocalSettings::shown(e->path, SettingsSchema::at(own, e->path)); !v.isNull())
        {
            seen.set(e->path, std::move(v));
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
    const auto add = [&out](const std::string& l)
    {
        if (std::find(out.begin(), out.end(), l) == out.end())
        {
            out.push_back(l);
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

        for (const auto* e : LocalSettings::all())
        {
            if (path != e->path && SettingsSchema::find(e->path) && SettingsSchema::locked(e->path, { lock }))
            {
                add(e->path);
            }
        }
    }

    return out;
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
    for (const auto& c : edit.changes)
    {
        if (aboutFleet(c.what))
        {
            continue;
        }

        const auto* local = LocalSettings::find(c.path);
        if (c.path == "assigned" || (local && *local->fixed))
        {
            return "'" + c.path + "' can't be changed here";
        }

        // It would be written, and nothing would happen: say so instead.
        if (!SettingsSchema::at(fleet, c.path).isNull() && !SettingsSchema::locked(c.path, locks))
        {
            return "the fleet decides '" + c.path + "': keep an own value first";
        }

        Json value;

        if (c.what == Do::Set)
        {
            if (const std::string wrong = LocalSettings::problem(c.path, c.value, whom); !wrong.empty())
            {
                return wrong;
            }

            value = LocalSettings::stored(c.path, c.value, SettingsSchema::at(*own, c.path), &why);

            if (!why.empty())
            {
                return why;
            }
        }

        SettingsSchema::set(own, c.path, std::move(value));
    }

    return {};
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
    // Alone too: when the fleet's settings have to be taken back, it is all there is. What was wrong with it before is not this edit's fault.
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
