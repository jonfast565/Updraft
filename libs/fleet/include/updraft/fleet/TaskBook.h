// +--------------------------------------------------------------------------------------------------+
// | File:        TaskBook.h                                                                          |
// | Description: The scheduled scripts of one machine.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Export.h"
#include "updraft/fleet/ScheduledTask.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::fleet
{

// The scheduled scripts of one machine. It decides what is due; the agent runs it and keeps what dump() gives. Every
// client uses it.
class UPDRAFT_FLEET_EXPORT TaskBook
{
public:
    static constexpr std::size_t kMost = 50;

    // false: what was kept is damaged. Then nothing runs, rather than something nobody signed or a slot for the second
    // time.
    bool restore(std::string_view text);
    std::string dump() const; // "" = no tasks

    std::string add(const Command& opened, const ApprovedBy& by); // "" or the code of why not: "too-many"
    bool remove(std::string_view id);
    bool setPaused(std::string_view id, bool paused);
    const ScheduledTask* find(std::string_view id) const;

    const std::vector<ScheduledTask>& all() const { return m_tasks; }

    const ScheduledTask* due(base::TimePoint now) const;            // the one that has waited longest
    std::string begin(std::string_view id, base::TimePoint slot);   // marks the slot as used; the id of the run
    std::vector<ScheduledTask> takeOver(base::TimePoint now);       // those that ended, taken out
    std::optional<base::TimePoint> next(base::TimePoint now) const; // when to look again

    // What runs next, soonest first and the paused ones last, for whoever sits at the machine: names and times, nothing
    // of the scripts.
    struct Coming
    {
        std::string id;
        std::string name;
        std::optional<base::TimePoint> next;
    }; // no `next`: it is paused

    std::vector<Coming> coming(base::TimePoint now) const;

    // Whether the people who signed it may still have it run here, and who reads what it prints.
    enum class Standing
    {
        Good,
        Wait,
        Ended
    }; // Wait: a certificate or the trust file is missing, which may change
    static Standing standing(const ScheduledTask& task, const Trust& trust, std::string_view machine,
                             base::TimePoint now, ApprovedBy* by);

private:
    std::vector<ScheduledTask> m_tasks;
};

} // namespace updraft::fleet
