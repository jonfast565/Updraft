#include "updraft/fleet/MachineSelector.h"

#include "updraft/base/Text.h"
#include "updraft/fleet/MachineCategories.h"
#include "updraft/fleet/MachineTags.h"

#include <algorithm>
#include <cctype>

namespace updraft::fleet
{

using base::Json;
using base::Text;

namespace
{

bool among(const std::vector<std::string>& all, const std::string& one)
{
    return std::find(all.begin(), all.end(), one) != all.end();
}

bool validGroup(const std::string& g)
{
    return !g.empty() && g.size() <= 40 &&
           std::all_of(g.begin(), g.end(),
                       [](unsigned char c)
                       {
                           return c < 0x80 && (std::isalnum(c) || c == '.' || c == '_' || c == '-');
                       });
}

bool validMachine(const std::string& m)
{
    return m.size() >= 8 && m.size() <= 64 && m.find_first_not_of("0123456789abcdef") == std::string::npos;
}

struct List
{
    const char* key;
    std::vector<std::string> MachineSelector::Part::* list;
    bool (*valid)(const std::string&);
    std::size_t most;
};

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

bool readPart(const Json& o, MachineSelector::Part* out, std::string* why)
{
    for (const auto& [key, value] : o.object())
    {
        const auto l = std::find_if(std::begin(kLists), std::end(kLists),
                                    [&](const List& x)
                                    {
                                        return key == x.key;
                                    });

        if (l == std::end(kLists))
        {
            *why = "'" + Text::leftUtf16(key, 40) + "' does not choose machines";
            return false;
        }

        if (!value.isArray() || value.size() > l->most)
        {
            *why = std::string(l->key) + " must be a list of at most " + std::to_string(l->most);
            return false;
        }

        for (const Json& one : value.array())
        {
            if (!one.isString() || !l->valid(one.asString()))
            {
                *why = std::string(l->key) + " has an entry that can't be one";
                return false;
            }

            if (!among(out->*(l->list), one.asString()))
            {
                (out->*(l->list)).push_back(one.asString());
            }
        }
    }

    return true;
}

Json partJson(const MachineSelector::Part& p)
{
    Json o = Json::Object{};

    if (p.all)
    {
        o.set("all", true);
    }

    for (const List& l : kLists)
    {
        if (const auto& v = p.*(l.list); !v.empty())
        {
            o.set(l.key, Json(Json::Array(v.begin(), v.end())));
        }
    }

    return o;
}

void tagsIn(const Json& node, std::set<std::string>* out)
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

} // namespace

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

    MachineSelector s;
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

        s.include.all = true;
    }

    if (given.contains("except"))
    {
        if (!given["except"].isObject())
        {
            *why = "\"except\" holds lists of machines";
            return std::nullopt;
        }

        if (!readPart(given["except"], &s.except, why))
        {
            return std::nullopt;
        }
    }

    if (!readPart(lists, &s.include, why))
    {
        return std::nullopt;
    }

    if (s.include.empty())
    {
        *why = "Say which machines.";
        return std::nullopt;
    }

    if (s.include.all && partJson(s.include).size() > 1)
    {
        *why = "all machines, or some: not both";
        return std::nullopt;
    }

    return s;
}

Json MachineSelector::toJson() const
{
    Json o = partJson(include);

    if (!except.empty())
    {
        o.set("except", partJson(except));
    }

    return o;
}

Verdict MachineSelector::in(const Part& p, const Subject& m, const SmartGroups::Conditions& smart)
{
    const auto shares = [](const std::vector<std::string>& wanted, const std::vector<std::string>& has)
    {
        return std::any_of(wanted.begin(), wanted.end(),
                           [&](const std::string& w)
                           {
                               return among(has, w);
                           });
    };

    if (p.all || among(p.machines, m.id) || shares(p.groups, m.groups) || shares(p.tags, m.tags))
    {
        return Verdict::Pass;
    }

    bool unknown = false;

    for (const std::string& id : p.smart)
    {
        const auto it = smart.find(id);
        const Verdict v = it == smart.end() ? Verdict::Unknown : RuleEngine::evaluateExpr(it->second, m.facts).verdict;

        if (v == Verdict::Pass)
        {
            return v;
        }

        unknown = unknown || v == Verdict::Unknown;
    }

    return unknown ? Verdict::Unknown : Verdict::Fail;
}

Verdict MachineSelector::matches(const Subject& m, const SmartGroups::Conditions& smart) const
{
    const Verdict yes = in(include, m, smart), no = in(except, m, smart);

    if (yes == Verdict::Fail || no == Verdict::Pass)
    {
        return Verdict::Fail;
    }

    return no == Verdict::Unknown ? Verdict::Unknown : yes;
}

std::set<std::string> MachineSelector::steeredBy(const SmartGroups::Conditions& smart) const
{
    std::set<std::string> tags;

    for (const Part* p : { &include, &except })
    {
        tags.insert(p->tags.begin(), p->tags.end());

        for (const std::string& id : p->smart)
        {
            if (const auto it = smart.find(id); it != smart.end())
            {
                tagsIn(it->second, &tags);
            }
        }
    }

    return tags;
}

} // namespace updraft::fleet
