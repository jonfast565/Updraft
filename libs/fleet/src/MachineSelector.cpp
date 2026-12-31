#include "updraft/fleet/MachineSelector.h"

#include "List.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/MachineCategories.h"
#include "updraft/rule_lang/MachineTags.h"
#include "updraft/rule_lang/RuleEngine.h"

#include <algorithm>
#include <cctype>

namespace updraft::fleet
{

using base::Json;
using base::Text;

namespace
{

bool validGroup(const std::string& g)
{
    const auto matches = [](unsigned char c)
    {
        return c < 0x80 && (std::isalnum(c) || c == '.' || c == '_' || c == '-');
    };

    return !g.empty() && g.size() <= 40 && std::all_of(g.begin(), g.end(), matches);
}

bool validMachine(const std::string& m)
{
    return m.size() >= 8 && m.size() <= 64 && m.find_first_not_of("0123456789abcdef") == std::string::npos;
}

const List kLists[] =
{
    {
        "groups",
        &MachineSelector::Part::groups,
        validGroup,
        MachineSelector::kMaxEach
    },
    {
        "tags",
        &MachineSelector::Part::tags,
        [](const std::string& t)
        {
            return MachineTags::valid(t);
        },
        MachineSelector::kMaxEach
    },
    {
        "smart",
        &MachineSelector::Part::smart,
        [](const std::string& s)
        {
            return MachineCategories::validId(s);
        },
        MachineSelector::kMaxEach
    },
    {
        "machines",
        &MachineSelector::Part::machines,
        validMachine,
        MachineSelector::kMaxMachines
    },
};

}

bool MachineSelector::among(const std::vector<std::string>& all, const std::string& one)
{
    return std::find(all.begin(), all.end(), one) != all.end();
}

bool MachineSelector::readEntries(const Json& list, bool (*valid)(const std::string&), std::vector<std::string>* out)
{
    for (const Json& one : list.array())
    {
        if (!one.isString() || !valid(one.asString()))
        {
            return false;
        }

        if (!among(*out, one.asString()))
        {
            out->push_back(one.asString());
        }
    }

    return true;
}

bool MachineSelector::readPart(const Json& o, MachineSelector::Part* out, std::string* why)
{
    for (const auto& [key, value] : o.object())
    {
        const auto matches = [&](const List& x)
        {
            return key == x.key;
        };

        const auto found = std::find_if(std::begin(kLists), std::end(kLists), matches);

        if (found == std::end(kLists))
        {
            *why = "'" + Text::leftUtf16(key, 40) + "' does not choose machines";

            return false;
        }

        if (!value.isArray() || value.size() > found->most)
        {
            *why = std::string(found->key) + " must be a list of at most " + std::to_string(found->most);

            return false;
        }

        if (!readEntries(value, found->valid, &(out->*(found->list))))
        {
            *why = std::string(found->key) + " has an entry that can't be one";

            return false;
        }
    }

    return true;
}

Json MachineSelector::partJson(const MachineSelector::Part& p)
{
    Json object = Json::Object{};

    if (p.all)
    {
        object.set("all", true);
    }

    for (const List& l : kLists)
    {
        if (const auto& v = p.*(l.list); !v.empty())
        {
            object.set(l.key, Json(Json::Array(v.begin(), v.end())));
        }
    }

    return object;
}

void MachineSelector::tagsIn(const Json& node, std::set<std::string>* out)
{
    for (const char* key : { "all", "any" })
    {
        for (const Json& n : node[key].array())
        {
            tagsIn(n, out);
        }
    }

    if (node["not"].isObject())
    {
        tagsIn(node["not"], out);
    }

    const std::string& fact = node["fact"].asString();
    if (MachineTags::isFact(fact))
    {
        out->insert(fact.substr(MachineTags::kFactPrefix.size(),
                                fact.size() - MachineTags::kFactPrefix.size() - MachineTags::kFactSuffix.size()));
    }
}

std::optional<MachineSelector> MachineSelector::parse(const Json& given, std::string* why)
{
    std::string ignored;
    if (!why)
    {
        why = &ignored;
    }

    if (!given.isObject())
    {
        *why = "expected which machines";

        return std::nullopt;
    }

    MachineSelector selector;
    Json lists = Json::Object{};

    for (const auto& [key, value] : given.object())
    {
        if (key != "all" && key != "except")
        {
            lists.set(key, value);
        }
    }

    if (given.contains("all"))
    {
        if (!given["all"].isBool() || !given["all"].asBool())
        {
            *why = "\"all\" must be true, if set";

            return std::nullopt;
        }

        selector.include.all = true;
    }

    if (given.contains("except"))
    {
        if (!given["except"].isObject())
        {
            *why = "\"except\" holds lists of machines";

            return std::nullopt;
        }

        if (!readPart(given["except"], &selector.except, why))
        {
            return std::nullopt;
        }
    }

    if (!readPart(lists, &selector.include, why))
    {
        return std::nullopt;
    }

    if (selector.include.empty())
    {
        *why = "Say which machines.";

        return std::nullopt;
    }

    if (selector.include.all && partJson(selector.include).size() > 1)
    {
        *why = "all machines, or some: not both";

        return std::nullopt;
    }

    return selector;
}

Json MachineSelector::toJson() const
{
    Json json = partJson(include);

    if (!except.empty())
    {
        json.set("except", partJson(except));
    }

    return json;
}

Verdict MachineSelector::in(const Part& p, const Subject& m, const SmartGroups::Conditions& smart)
{
    const auto shares = [](const std::vector<std::string>& wanted, const std::vector<std::string>& has)
    {
        const auto matches = [&](const std::string& w)
        {
            return among(has, w);
        };

        return std::any_of(wanted.begin(), wanted.end(), matches);
    };

    if (p.all || among(p.machines, m.id) || shares(p.groups, m.groups) || shares(p.tags, m.tags))
    {
        return Verdict::Pass;
    }

    bool unknown = false;

    for (const std::string& id : p.smart)
    {
        const auto it = smart.find(id);
        const Verdict verdict =
            it == smart.end() ? Verdict::Unknown : RuleEngine::evaluateExpr(it->second, m.facts).verdict;

        if (verdict == Verdict::Pass)
        {
            return verdict;
        }

        unknown = unknown || verdict == Verdict::Unknown;
    }

    return unknown ? Verdict::Unknown : Verdict::Fail;
}

Verdict MachineSelector::matches(const Subject& m, const SmartGroups::Conditions& smart) const
{
    const Verdict yes = in(include, m, smart);
    const Verdict no = in(except, m, smart);

    if (yes == Verdict::Fail || no == Verdict::Pass)
    {
        return Verdict::Fail;
    }

    return no == Verdict::Unknown ? Verdict::Unknown : yes;
}

void MachineSelector::addSteering(const Part& part, const SmartGroups::Conditions& smart, std::set<std::string>* tags)
{
    tags->insert(part.tags.begin(), part.tags.end());

    for (const std::string& id : part.smart)
    {
        if (const auto it = smart.find(id); it != smart.end())
        {
            tagsIn(it->second, tags);
        }
    }
}

std::set<std::string> MachineSelector::steeredBy(const SmartGroups::Conditions& smart) const
{
    std::set<std::string> tags;

    for (const Part* part : { &include, &except })
    {
        addSteering(*part, smart, &tags);
    }

    return tags;
}

} // namespace updraft::fleet
