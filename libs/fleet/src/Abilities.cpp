#include "updraft/fleet/Abilities.h"

#include "updraft/fleet/CommandCodec.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;

std::optional<Abilities::Why> Abilities::lacks(CommandAction a) const
{
    const auto it = m_missing.find(a);

    return it == m_missing.end() ? std::nullopt : std::optional(it->second);
}

const std::map<Abilities::Why, std::string>& Abilities::names()
{
    static const std::map<Why, std::string> kNames
    {
        {
            Why::OldSystem,
            "old-system"
        },
        {
            Why::System,
            "system"
        },
        {
            Why::NoScreen,
            "no-screen"
        },
        {
            Why::NoWindow,
            "no-window"
        },
        {
            Why::NoManager,
            "no-manager"
        }
    };

    return kNames;
}

Json Abilities::toJson() const
{
    Json out = Json::Object{};

    for (const auto& [action, why] : m_missing)
    {
        out.set(CommandCodec::actionName(action), names().at(why));
    }

    return out;
}

Abilities Abilities::read(const Json& json)
{
    Abilities out;

    if (!json.isObject())
    {
        return out;
    }

    for (const auto& [name, code] : json.object())
    {
        const auto isCode = [&code = code](const auto& known)
        {
            return code.isString() && known.second == code.asString();
        };

        const auto action = CommandCodec::actionFromName(name);
        const auto why = std::find_if(names().begin(), names().end(), isCode);
        if (action && why != names().end())
        {
            out.lack(*action, why->first);
        }
    }

    return out;
}

std::string Abilities::words(Why why)
{
    switch (why)
    {
    case Why::OldSystem:
        return "Its system is too old for this.";
    case Why::System:
        return "Not possible with its system.";
    case Why::NoScreen:
        return "Its screen can't be shared. On Linux, run the script template “Prepare a Linux desktop for remote "
               "control” there.";
    case Why::NoWindow:
        return "The Updraft window isn't installed there.";
    case Why::NoManager:
        return "It has no package manager that Updraft knows.";
    }

    return {};
}

} // namespace updraft::fleet
