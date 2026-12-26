#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"
#include "updraft/model/SystemItems.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft {

// How the operating system's settings stand on one machine, and what the agent did about them since it last said so. Names, states and
// reasons; never a value or what is in a file. Sent while `system.apply` isn't off.
struct UPDRAFT_MODEL_EXPORT SystemReport {
    using States = std::map<std::string, SystemState>;        // by SystemItem::id()
    struct Event {
        std::string id, what, why;                            // what: put-back, taken-back, given-back, undone
        bool operator==(const Event &) const = default;
    };
    static constexpr std::size_t kMostStates = 4 * SystemItems::kMost + 3;
    static constexpr std::size_t kMostEvents = 100;
    static constexpr std::size_t kMostWhy = 200;

    std::string at;                                           // when it was made: the same report twice is one
    States states;
    std::vector<Event> events;

    static bool validId(std::string_view id);
    static bool tells(std::string_view what);                 // one of the four; a first setting is told by its state
    static std::string pathOf(std::string_view id);           // "system.services" for "service:web"
    static States below(const States &all, std::string_view path);   // those of one setting

    static base::Json toJson(const States &states);
    static std::optional<States> statesFrom(const base::Json &j);
    base::Json toJson() const;
    static std::optional<SystemReport> read(const base::Json &j);   // null when any of it is not as it should be
    // kept.differing: how many are not as wished; "unknown" unless that is certain. setting.<name>.state, with a dot for the colon.
    std::map<std::string, base::Json> facts() const;
};

// What people read about them, in every window and tool.
class UPDRAFT_MODEL_EXPORT SystemWords {
public:
    static std::string name(std::string_view id);             // "Firewall", "Service web"
    static std::string shortName(std::string_view id);        // "web": below the setting it belongs to
    static std::string state(SystemState::Is is);             // "In place"
    static std::string reason(const std::string &why);        // a code in words; a tool's own words stay
    static std::string line(const SystemState &s);            // "Could not be set: it would cut off sshd (22/tcp)"
    static std::string event(std::string_view what);          // "Put back"
    // Those that are not in place first, and at most so many lines; the rest is counted.
    static std::vector<std::string> lines(const SystemReport::States &states, std::size_t most);
    static std::string tally(const std::map<SystemState::Is, int> &counts);   // "In place on 40, differs on 2"
    static std::string sum(const SystemReport::States &states);   // "In place", "2 of 5 not in place"; "" = there are none
    static bool wrong(SystemState::Is is);                    // it should be otherwise, and somebody can do something about it
};

} // namespace updraft
