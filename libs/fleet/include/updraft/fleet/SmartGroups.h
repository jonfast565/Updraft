// +--------------------------------------------------------------------------------------------------+
// | File:        SmartGroups.h                                                                       |
// | Description: Conditions that were given a name: "Laptops low on space" is `disk.free < 10 GB`.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// Conditions that were given a name: "Laptops low on space" is `disk.free < 10 GB`. Which machines are in it is worked
// out each time from what they reported last, so nobody keeps a list; a machine that can't be told is not in it.
class UPDRAFT_FLEET_EXPORT SmartGroups
{
public:
    static constexpr std::size_t kMax = 100;
    static constexpr std::size_t kMaxWhereChars = 2000;

    struct Group
    {
        // where: in the rule language
        std::string id;
        std::string name;
        std::string where;
        bool operator==(const Group&) const = default;
    };

    static std::optional<SmartGroups> parse(const base::Json& list, std::string* why); // [{"id", "name", "where"}]
    base::Json toJson() const;
    static std::string whereProblem(std::string_view where); // "" = it can be asked

    const std::vector<Group>& all() const { return m_all; }

    const Group* find(std::string_view id) const;
    using Conditions = std::map<std::string, base::Json>; // by id, as RuleEngine reads them
    Conditions conditions() const;

private:
    bool hasLike(const Group& group) const; // one with its id or its name

    std::vector<Group> m_all;
};

} // namespace updraft::fleet
