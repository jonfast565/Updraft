// +--------------------------------------------------------------------------------------------------+
// | File:        MachineCategories.h                                                                 |
// | Description: What the machines of a fleet are sorted by: a few categories (Role, Site, ...),     |
// |              each with the values an admin gave it.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"

#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// What the machines of a fleet are sorted by: a few categories (Role, Site, ...), each with the values an admin gave
// it. A machine has at most one value of each, kept as the tag "<category>.<value>" ("role.kiosk"), so that rules,
// filters and commands find it like any other tag. A machine without a value is "Not set": that is shown, and never
// guessed.
class UPDRAFT_FLEET_EXPORT MachineCategories
{
public:
    static constexpr std::size_t kMaxCategories = 10;
    static constexpr std::size_t kMaxValues = 500;
    static constexpr std::size_t kMaxNameChars = 60;

    struct Value
    {
        std::string id;
        std::string name;
        bool operator==(const Value&) const = default;
    };

    struct Category
    {
        std::string id;
        std::string name;
        std::vector<Value> values;

        std::string tag(const Value& v) const { return id + "." + v.id; }

        bool operator==(const Category&) const = default;
    };

    // [{"id": "role", "name": "Role", "values": [{"id": "kiosk", "name": "Kiosk"}]}]
    static std::optional<MachineCategories> parse(const base::Json& list, std::string* why);
    base::Json toJson() const;
    static MachineCategories starting();      // Role, Environment, Site, Department: nobody gave them values yet
    static bool validId(std::string_view id); // of a category or a value: no dot, that is what separates them
    static bool validName(std::string_view name);
    static std::string idFor(std::string_view name); // "Front desk" -> "front-desk": still to be checked

    const std::vector<Category>& all() const { return m_all; }

    const Category*
    owner(std::string_view tag) const; // the category a tag would belong to, whether it has that value or not
    const Value* value(std::string_view tag) const; // null: no category has it
    std::string label(std::string_view tag) const;  // "Role: Kiosk"; the tag itself when no category has it
    std::vector<std::string>
    valuesIn(const std::vector<std::string>& tags) const; // the tags that are values, in the order of the categories
    // Why these tags can't be on one machine: two values of one category. "" = they can.
    std::string problem(const std::vector<std::string>& tags) const;

private:
    static bool only(const base::Json& o, std::initializer_list<std::string_view> names);
    static std::string readValues(const base::Json& list, Category* category); // "" or why not

    std::vector<Category> m_all;
};

} // namespace updraft::fleet
