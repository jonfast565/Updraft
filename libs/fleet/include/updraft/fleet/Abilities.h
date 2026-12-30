// +--------------------------------------------------------------------------------------------------+
// | File:        Abilities.h                                                                         |
// | Description: What a machine can't do with the system it has, as it says itself: agents and old   |
// |              clients send it with their reports, and server, console and updraftctl offer        |
// |              nothing that is in it.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet/Export.h"

#include <map>
#include <optional>
#include <string>

namespace updraft::fleet
{

// What a machine can't do with the system it has, as it says itself: agents and old clients send it with their
// reports, and server, console and updraftctl offer nothing that is in it. What isn't in it may be possible: a machine
// that says nothing is never taken for one that can't. It is no setting: what its owner switched off is not in here.
class UPDRAFT_FLEET_EXPORT Abilities
{
public:
    enum class Why
    {
        OldSystem, // a client for old systems, which has no such thing
        System,    // this kind of system has no such thing, or Updraft can't do it there
        NoScreen,  // the session at its screen can't be shared
        NoWindow,  // the program that shows the screen isn't installed
        NoManager  // no package manager that Updraft knows
    };

    void lack(CommandAction a, Why why) { m_missing.insert_or_assign(a, why); }

    std::optional<Why> lacks(CommandAction a) const;

    bool empty() const { return m_missing.empty(); }

    base::Json toJson() const;                     // {"terminal": "old-system"}
    static Abilities read(const base::Json& json); // what this version doesn't know is left out
    static std::string words(Why why);             // a sentence about the machine

    bool operator==(const Abilities&) const = default;

private:
    static const std::map<Why, std::string>& names();
    std::map<CommandAction, Why> m_missing;
};

} // namespace updraft::fleet
