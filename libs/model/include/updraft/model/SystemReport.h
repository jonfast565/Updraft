// +--------------------------------------------------------------------------------------------------+
// | File:        SystemReport.h                                                                      |
// | Description: How the operating system's settings stand on one machine, and what the agent did    |
// |              about them since it last said so.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"
#include "updraft/model/SystemItems.h"
#include "updraft/model/SystemState.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// How the operating system's settings stand on one machine, and what the agent did about them since it last said so.
// Names, states and reasons; never a value or what is in a file. Sent while `system.apply` isn't off.
struct UPDRAFT_MODEL_EXPORT SystemReport
{
    using States = std::map<std::string, SystemState>; // by SystemItem::id()

    struct Event
    {
        // what: put-back, taken-back, given-back, undone
        std::string id;
        std::string what;
        std::string why;
        bool operator==(const Event&) const = default;
    };

    static constexpr std::size_t kMostStates = 4 * SystemItems::kMost + 3;
    static constexpr std::size_t kMostEvents = 100;
    static constexpr std::size_t kMostWhy = 200;

    std::string at; // when it was made: the same report twice is one
    States states;
    std::vector<Event> events;

    static bool validId(std::string_view id);
    static bool tells(std::string_view what);       // one of the four; a first setting is told by its state
    static std::string pathOf(std::string_view id); // "system.services" for "service:web"
    static States below(const States& all, std::string_view path); // those of one setting

    static base::Json toJson(const States& states);
    static std::optional<States> statesFrom(const base::Json& j);
    base::Json toJson() const;
    static std::optional<SystemReport> read(const base::Json& j); // null when any of it is not as it should be
    // kept.differing: how many are not as wished; "unknown" unless that is certain. setting.<name>.state, with a dot
    // for the colon.
    std::map<std::string, base::Json> facts() const;

    static bool isPath(const std::string& word);
    static std::string oneLine(const std::string& s);
};

} // namespace updraft
