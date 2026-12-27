#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/RuleEngine.h"
#include "updraft/fleet/SmartGroups.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::fleet
{

// Which machines something is for: all of them, or those in any of these groups, with any of these tags (a category's value is one), in any of
// these smart groups, or named; and never those in `except`. Whether it holds for a machine can be unknown, and unknown is not yes.
class UPDRAFT_FLEET_EXPORT MachineSelector
{
public:
    static constexpr std::size_t kMaxEach = 200;
    static constexpr std::size_t kMaxMachines = 1000;

    struct Part
    {
        bool all = false;
        std::vector<std::string> groups, tags, smart, machines;

        bool empty() const { return !all && groups.empty() && tags.empty() && smart.empty() && machines.empty(); }

        bool operator==(const Part&) const = default;
    };

    struct Subject
    {
        std::string id;
        std::vector<std::string> groups, tags;
        base::Json facts;
    };

    Part include, except;

    // {"all": true} or {"groups": [...], "tags": [...], "smart": [...], "machines": [...]}, and "except": the same lists
    static std::optional<MachineSelector> parse(const base::Json& o, std::string* why);
    base::Json toJson() const;
    Verdict matches(const Subject& m, const SmartGroups::Conditions& smart) const; // Pass, Fail or Unknown
    // The tags that decide about it, those in the conditions of its smart groups included.
    std::set<std::string> steeredBy(const SmartGroups::Conditions& smart) const;
    bool operator==(const MachineSelector&) const = default;

private:
    static Verdict in(const Part& p, const Subject& m, const SmartGroups::Conditions& smart);
};

} // namespace updraft::fleet
