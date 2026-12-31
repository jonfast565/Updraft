// +--------------------------------------------------------------------------------------------------+
// | File:        UpdateHolds.h                                                                       |
// | Description: The Windows updates that signed commands hold back, each until a last day.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The Windows updates a signed command holds back on this machine: single ones by KB number, or all of them for up to
// 35 days. Every hold has a last day; what is over, released or no longer allowed by the owner is lifted by the next
// upkeep. Only what the agent set itself is ever undone.

#include "updraft/base/Time.h"
#include "updraft/machine_facts/Export.h"
#include "updraft/rule_lang/PackageRef.h"
#include "updraft/rule_lang/Packages.h"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_MACHINE_FACTS_EXPORT UpdateHolds
{
public:
    static constexpr int kPauseDays = 35; // how long Windows pauses from the start date it is given
    // What was saved; anything unreadable is no holds.
    static UpdateHolds read(std::string_view json);
    std::string dump() const; // "" when there is nothing to remember

    bool empty() const { return m_kbs.empty() && m_until.empty() && m_written.empty(); }

    // "" or why not: hold-ended (its last day is not after today), hold-too-long.
    static std::string refusal(const fleet::Packages& hold, int maxDays, base::TimePoint now);
    void hold(const fleet::Packages& p);
    void release(const std::vector<fleet::PackageRef>& kbs); // none = everything
    void forget(const std::vector<fleet::PackageRef>& kbs);  // installed: nothing is left to hold
    void expire(base::TimePoint now);
    // The hold that made this out of `before` failed: `before` counts again, and what it may have set is lifted.
    void undo(const UpdateHolds& before);
    // Windows now is as this says: what was only waiting to be lifted is forgotten.
    void settled();

    bool paused() const { return !m_until.empty(); }

    std::vector<std::string> held() const; // KB numbers, without those being lifted
    // For the fixed script, through its environment: HIDE, SHOW, PAUSE (a start date, or empty) and OURS.
    std::map<std::string, std::string> values() const;
    // os.updates_held, and os.updates_on_hold where this agent holds any (else Windows' own answer stays).
    void addFacts(base::Json* facts) const;
    static std::string plusDays(const std::string& date, int days);

private:
    static std::string startFor(const std::string& until) { return plusDays(until, -kPauseDays); }

    std::map<std::string, std::string> m_kbs; // KB5127648 -> the day it is let go; "" = to be lifted
    std::string m_until;                      // the day everything is let go; "" = not paused
    std::vector<std::string> m_written; // start dates this agent may have written: only those are taken away again
};

} // namespace updraft::agent
