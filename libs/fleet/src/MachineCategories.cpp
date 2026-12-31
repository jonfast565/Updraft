#include "updraft/fleet/MachineCategories.h"

#include "updraft/base/Text.h"
#include "updraft/rule_lang/MachineTags.h"

#include <algorithm>
#include <iterator>
#include <set>

namespace updraft::fleet
{

using base::Json;
using base::Text;

namespace
{

template <typename T>
const T* withId(const std::vector<T>& all, std::string_view id)
{
    const auto hasId = [&](const T& one)
    {
        return one.id == id;
    };

    const auto it = std::find_if(all.begin(), all.end(), hasId);

    return it == all.end() ? nullptr : &*it;
}

// The id and the name of a category or a value, each once among `seen`; "" or why not.
template <typename T>
std::string read(const Json& o, const std::string& what, std::vector<T>* all)
{
    T one;
    one.id = o["id"].asString();
    one.name = o["name"].asString();

    if (!MachineCategories::validId(one.id))
    {
        return "the id of a " + what + " is lower-case letters, digits, '_' or '-'";
    }

    if (!MachineCategories::validName(one.name))
    {
        return "the name of a " + what + " is one line of at most " + std::to_string(MachineCategories::kMaxNameChars) +
               " characters";
    }

    const std::string lower = Text::lower(one.name);
    for (const T& had : *all)
    {
        if (had.id == one.id || Text::lower(had.name) == lower)
        {
            return "there are two of the " + what + " \"" + one.name + "\"";
        }
    }

    all->push_back(std::move(one));
    return {};
}

} // namespace

bool MachineCategories::only(const Json& o, std::initializer_list<std::string_view> names)
{
    const auto matches = [&](const auto& m)
    {
        return std::find(names.begin(), names.end(), m.first) != names.end();
    };

    return o.isObject() && std::all_of(o.object().begin(), o.object().end(), matches);
}

bool MachineCategories::validId(std::string_view id)
{
    return id.size() < MachineTags::kMaxTagChars && MachineTags::valid(id) && id.find('.') == std::string_view::npos;
}

bool MachineCategories::validName(std::string_view name)
{
    const auto control = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
    };

    return !Text::trimmed(std::string(name)).empty() && Text::utf16Length(name) <= kMaxNameChars &&
           std::none_of(name.begin(), name.end(), control);
}

std::string MachineCategories::idFor(std::string_view name)
{
    std::string id;

    for (const char c : MachineTags::tidy(name))
    {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
        if (plain)
        {
            id += c;
        }
        else if (!id.empty() && id.back() != '-')
        {
            id += '-';
        }
    }

    while (!id.empty() && id.back() == '-')
    {
        id.pop_back();
    }

    return id;
}

std::string MachineCategories::readValues(const Json& list, Category* category)
{
    if (list.size() > kMaxValues)
    {
        return category->name + " can have at most " + std::to_string(kMaxValues) + " values";
    }

    for (const Json& value : list.array())
    {
        if (!only(value, { "id", "name" }))
        {
            return "a value has an id and a name";
        }

        if (const std::string bad = read(value, "value", &category->values); !bad.empty())
        {
            return category->name + ": " + bad;
        }

        const std::string tag = category->tag(category->values.back());
        if (!MachineTags::valid(tag))
        {
            return category->name + ": \"" + tag + "\" is too long: " + MachineTags::kTagRule;
        }
    }

    return {};
}

std::optional<MachineCategories> MachineCategories::parse(const Json& list, std::string* why)
{
    const auto refuse = [&](const std::string& reason)
    {
        if (why)
        {
            *why = reason;
        }

        return std::nullopt;
    };

    if (!list.isArray() || list.size() > kMaxCategories)
    {
        return refuse("expected a list of at most " + std::to_string(kMaxCategories) + " categories");
    }

    MachineCategories out;

    for (const Json& o : list.array())
    {
        if (!only(o, { "id", "name", "values" }) || !o["values"].isArray())
        {
            return refuse("a category has an id, a name and a list of values");
        }

        if (const std::string bad = read(o, "category", &out.m_all); !bad.empty())
        {
            return refuse(bad);
        }

        if (const std::string bad = readValues(o["values"], &out.m_all.back()); !bad.empty())
        {
            return refuse(bad);
        }
    }

    return out;
}

Json MachineCategories::toJson() const
{
    Json list = Json::Array{};

    for (const Category& c : m_all)
    {
        Json values = Json::Array{};

        for (const Value& v : c.values)
        {
            values.push(Json().set("id", v.id).set("name", v.name));
        }

        list.push(Json().set("id", c.id).set("name", c.name).set("values", std::move(values)));
    }

    return list;
}

MachineCategories MachineCategories::starting()
{
    MachineCategories categories;

    categories.m_all =
    {
        {
            "role",
            "Role",
            {}
        },
        {
            "environment",
            "Environment",
            {}
        },
        {
            "site",
            "Site",
            {}
        },
        {
            "department",
            "Department",
            {}
        }
    };

    return categories;
}

const MachineCategories::Category* MachineCategories::owner(std::string_view tag) const
{
    const auto dot = tag.find('.');

    return dot == std::string_view::npos ? nullptr : withId(m_all, tag.substr(0, dot));
}

const MachineCategories::Value* MachineCategories::value(std::string_view tag) const
{
    const Category* category = owner(tag);

    return category ? withId(category->values, tag.substr(category->id.size() + 1)) : nullptr;
}

std::string MachineCategories::label(std::string_view tag) const
{
    const Value* currentValue = value(tag);

    return currentValue ? owner(tag)->name + ": " + currentValue->name : std::string(tag);
}

std::vector<std::string> MachineCategories::valuesIn(const std::vector<std::string>& tags) const
{
    std::vector<std::string> out;

    for (const Category& category : m_all)
    {
        const auto isItsValue = [&](const std::string& tag)
        {
            return owner(tag) == &category && value(tag);
        };

        std::copy_if(tags.begin(), tags.end(), std::back_inserter(out), isItsValue);
    }

    return out;
}

std::string MachineCategories::problem(const std::vector<std::string>& tags) const
{
    std::set<const Category*> had;
    for (const std::string& t : valuesIn(tags))
    {
        if (!had.insert(owner(t)).second)
        {
            return "a machine has one value of " + owner(t)->name;
        }
    }

    return {};
}

} // namespace updraft::fleet
