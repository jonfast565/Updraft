// +--------------------------------------------------------------------------------------------------+
// | File:        TaskRunner.h                                                                        |
// | Description: Runs the scheduled scripts of this machine (fleet::TaskBook) when they are due.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/fleet/ScheduledTask.h"
#include "updraft/fleet/TaskBook.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"

#include <functional>
#include <string>

namespace updraft::agent
{

// Runs the scheduled scripts of this machine (fleet::TaskBook) when they are due. Before every run it asks again
// whether the people who signed one still may, and what the machine's owner allows now. One script runs at a time: a
// task waits for its turn inside its slot.
class UPDRAFT_AGENT_EXPORT TaskRunner
{
public:
    struct Host
    {
        std::function<base::TimePoint()> now;
        std::function<const Trust&()> trust;
        std::function<std::string(const fleet::Script&)> refusal; // "" = it may run now; "busy" = later
        std::function<bool(const fleet::Command& run, const fleet::ApprovedBy& by)>
            start; // `run`: the task's script under the run's own id
        std::function<void(const std::string& id, const std::string& outcome, const std::string& code)>
            result; // final, of a task or a run
        std::function<void(const std::string& state)> save;
        std::function<void(const std::string& level, const std::string& message)> log;
    };

    static constexpr std::chrono::seconds kLook
    {
        20
    }; // the clock may be set, and the machine may sleep: it looks, rather than waits

    TaskRunner(io::Scheduler& scheduler, std::string machine, Host host);

    void resume(const std::string& state);
    std::string add(const fleet::Command& opened, const fleet::ApprovedBy& by); // "" or why not: too-many, start

    bool holds(const std::string& id) const { return m_book.find(id) != nullptr; }

    bool stop(const std::string& id);
    bool pause(const std::string& id, bool paused); // false: it already is, or there is none

    const fleet::TaskBook& book() const { return m_book; }

    void look(); // also run by its own timer while there are tasks

private:
    void run(const fleet::ScheduledTask& task);
    void store();
    void end(const std::string& id, const std::string& outcome, const std::string& code);

    std::string m_machine;
    Host m_host;
    io::Timer m_timer;
    fleet::TaskBook m_book;
};

} // namespace updraft::agent
