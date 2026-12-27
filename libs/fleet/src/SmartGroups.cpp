#include "updraft/fleet/SmartGroups.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/MachineCategories.h"
#include "updraft/fleet/RuleLanguage.h"

#include <algorithm>

namespace updraft::fleet
{

using base::Json;
using base::Text;

std::string SmartGroups::whereProblem(std::string_view where)
{
    if (Text::utf16Length(where) > kMaxWhereChars)
    {
        return "a condition is at most " + std::to_string(kMaxWhereChars) + " characters";
    }

    const auto search = RuleLanguage::parseCondition(where);
    return search.ok() ? std::string() : search.problem();
}

std::optional<SmartGroups> SmartGroups::parse(const Json& list, std::string* why)
{
    const auto refuse = [&](const std::string& reason)
    {
        if (why)
        {
            *why = reason;
        }

        return std::nullopt;
    };

    if (!list.isArray() || list.size() > kMax)
    {
        return refuse("expected a list of at most " + std::to_string(kMax) + " smart groups");
    }

    SmartGroups out;

    for (const Json& o : list.array())
    {
        const Group g
        {
            o["id"].asString(),
            o["name"].asString(),
            o["where"].asString()
        };

        if (!o.isObject() || o.size() != 3 || !o["id"].isString() || !o["name"].isString() || !o["where"].isString())
        {
            return refuse("a smart group has an id, a name and a condition");
        }

        if (!MachineCategories::validId(g.id))
        {
            return refuse("the id of a smart group is lower-case letters, digits, '_' or '-'");
        }

        if (!MachineCategories::validName(g.name))
        {
            return refuse("the name of a smart group is one line of at most " +
                          std::to_string(MachineCategories::kMaxNameChars) + " characters");
        }

        for (const Group& had : out.m_all)
        {
            if (had.id == g.id || Text::lower(had.name) == Text::lower(g.name))
            {
                return refuse("there are two smart groups \"" + g.name + "\"");
            }
        }

        if (const std::string bad = whereProblem(g.where); !bad.empty())
        {
            return refuse(g.name + ": " + bad);
        }

        out.m_all.push_back(g);
    }

    return out;
}

Json SmartGroups::toJson() const
{
    Json list = Json::Array{};

    for (const Group& g : m_all)
    {
        list.push(Json().set("id", g.id).set("name", g.name).set("where", g.where));
    }

    return list;
}

SmartGroups::Conditions SmartGroups::conditions() const
{
    Conditions all;

    for (const Group& g : m_all)
    {
        all[g.id] = RuleLanguage::parseCondition(g.where).expr;
    }

    return all;
}

const SmartGroups::Group* SmartGroups::find(std::string_view id) const
{
    const auto it = std::find_if(m_all.begin(), m_all.end(),
                                 [&](const Group& g)
                                 {
                                     return g.id == id;
                                 });
    return it == m_all.end() ? nullptr : &*it;
}

} // namespace updraft::fleet
