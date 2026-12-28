#include "updraft/settings/SettingsEdit.h"

#include "FleetActions.h"
#include "updraft/settings/LocalSettings.h"
#include "updraft/settings/SettingWords.h"
#include "Verb.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <set>

namespace updraft::settings
{

using base::Json;
using Do = SettingsEdit::Do;

namespace
{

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
    auto hasWhat = [what](const Verb& v)
    {
        return v.what == what;
    };

    return *std::find_if(std::begin(kVerbs), std::end(kVerbs), std::move(hasWhat));
}

}

std::string SettingsEdit::dump() const
{
    Json list = Json::Array{};

    for (const Change& c : changes)
    {
        Json json = Json().set("do", verb(c.what).name).set("path", c.path);

        if (c.what == Do::Set)
        {
            json.set("value", c.value);
        }

        list.push(std::move(json));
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
    const auto parsed = Json::parse(text, &err, { 32, true });

    if (!parsed)
    {
        return fail("the changes can't be read: " + err);
    }

    if (!parsed->isObject() || (*parsed)["format"].integer() != 1 || !(*parsed)["base"].isString() ||
        !(*parsed)["changes"].isArray())
    {
        return fail("these are no changes of settings");
    }

    SettingsEdit edit;
    edit.base = (*parsed)["base"].asString();

    std::set<std::pair<std::string, bool>> seen;
    for (const Json& one : (*parsed)["changes"].array())
    {
        const auto matches = [&](const Verb& known)
        {
            return one["do"].asString() == known.name;
        };

        const auto found = std::find_if(std::begin(kVerbs), std::end(kVerbs), matches);

        if (found == std::end(kVerbs))
        {
            return fail("one of the changes says nothing to do");
        }

        const std::string& path = one["path"].asString();

        if (path == "declined" ||
            (FleetActions::aboutFleet(found->what) ? !SettingsSchema::find(path) : !LocalSettings::any(path)))
        {
            return fail("there is no setting '" + path.substr(0, 80) + "'");
        }

        if (!seen.emplace(path, FleetActions::aboutFleet(found->what)).second)
        {
            return fail(path + " is changed twice");
        }

        if (found->what == Do::Set && one["value"].isNull())
        {
            return fail(path + " has no value");
        }

        edit.changes.push_back({ found->what, path, found->what == Do::Set ? one["value"] : Json() });
    }

    if (edit.changes.empty() || edit.changes.size() > kMost)
    {
        return fail("there is nothing to change");
    }

    return edit;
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

} // namespace updraft::settings
