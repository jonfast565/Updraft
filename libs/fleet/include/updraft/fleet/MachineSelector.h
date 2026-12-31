// +--------------------------------------------------------------------------------------------------+
// | File:        MachineSelector.h                                                                   |
// | Description: Which machines something is for: all of them, or those in any of these groups, with |
// |              any of these tags (a category's value is one), in any of these smart groups, or     |
// |              named; and never those in `except`.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/SmartGroups.h"
#include "updraft/rule_lang/Verdict.h"

#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::fleet
{

// Which machines something is for: all of them, or those in any of these groups, with any of these tags (a category's
// value is one), in any of these smart groups, or named; and never those in `except`. Whether it holds for a machine
// can be unknown, and unknown is not yes.
class UPDRAFT_FLEET_EXPORT MachineSelector
{
public:
    static constexpr std::size_t kMaxEach = 200;
    static constexpr std::size_t kMaxMachines = 1000;

    struct Part
    {
        bool all = false;
        std::vector<std::string> groups;
        std::vector<std::string> tags;
        std::vector<std::string> smart;
        std::vector<std::string> machines;

        bool empty() const { return !all && groups.empty() && tags.empty() && smart.empty() && machines.empty(); }

        bool operator==(const Part&) const = default;
    };

    struct Subject
    {
        std::string id;
        std::vector<std::string> groups;
        std::vector<std::string> tags;
        base::Json facts;
    };

    Part include;
    Part except;

    // {"all": true} or {"groups": [...], "tags": [...], "smart": [...], "machines": [...]}, and "except": the same
    // lists
    static std::optional<MachineSelector> parse(const base::Json& o, std::string* why);
    base::Json toJson() const;
    Verdict matches(const Subject& m, const SmartGroups::Conditions& smart) const; // Pass, Fail or Unknown
    // The tags that decide about it, those in the conditions of its smart groups included.
    std::set<std::string> steeredBy(const SmartGroups::Conditions& smart) const;
    bool operator==(const MachineSelector&) const = default;

private:
    static bool among(const std::vector<std::string>& all, const std::string& one);
    // Each entry once; false: one that `valid` doesn't take.
    static bool readEntries(const base::Json& list, bool (*valid)(const std::string&), std::vector<std::string>* out);
    static bool readPart(const base::Json& o, MachineSelector::Part* out, std::string* why);
    static base::Json partJson(const MachineSelector::Part& p);
    static void tagsIn(const base::Json& node, std::set<std::string>* out);
    static void addSteering(const Part& part, const SmartGroups::Conditions& smart, std::set<std::string>* tags);

    static Verdict in(const Part& p, const Subject& m, const SmartGroups::Conditions& smart);
};

} // namespace updraft::fleet
