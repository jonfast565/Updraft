// +--------------------------------------------------------------------------------------------------+
// | File:        SystemWords.h                                                                       |
// | Description: What people read about them, in every window and tool.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"
#include "updraft/model/SystemReport.h"
#include "updraft/model/SystemState.h"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// What people read about them, in every window and tool.
class UPDRAFT_MODEL_EXPORT SystemWords
{
public:
    static std::string name(std::string_view id);      // "Firewall", "Service web"
    static std::string shortName(std::string_view id); // "web": below the setting it belongs to
    static std::string state(SystemState::Is is);      // "In place"
    static std::string reason(const std::string& why); // a code in words; a tool's own words stay
    static std::string line(const SystemState& s);     // "Could not be set: it would cut off sshd (22/tcp)"
    static std::string event(std::string_view what);   // "Put back"
    // Those that are not in place first, and at most so many lines; the rest is counted.
    static std::vector<std::string> lines(const SystemReport::States& states, std::size_t most);
    static std::string tally(const std::map<SystemState::Is, int>& counts); // "In place on 40, differs on 2"
    static std::string
    sum(const SystemReport::States& states); // "In place", "2 of 5 not in place"; "" = there are none
    static bool wrong(SystemState::Is is);   // it should be otherwise, and somebody can do something about it
};

} // namespace updraft
