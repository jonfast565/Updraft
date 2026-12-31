// +--------------------------------------------------------------------------------------------------+
// | File:        WorkControl.h                                                                       |
// | Description: Stops, pauses and resumes one piece of work: what a signed command started, or, for |
// |              the tray app, the install job.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/Work.h"
#include "updraft/agent/WorkRef.h"
#include "updraft/agent_install/WorkAnswer.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/JobControl.h"
#include "updraft/io/Timer.h"

#include <chrono>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent
{

class Voice;

// Stops, pauses and resumes one piece of work: what a signed command started, or, for the tray app, the install job.
// Only what can be undone is stopped (an install rolls back). A pause lasts until resume or stop, or until its end (at
// most kMaxPauseHours away), when the work goes on by itself; it does not outlive the agent.
class UPDRAFT_AGENT_EXPORT WorkControl
{
public:
    using Op = fleet::JobControl::Op;
    // The fleet hears that a command's work is paused, or going again: not its last result.
    using Tell = std::function<void(const std::string& command, const std::string& code)>;

    static constexpr int kMaxPauseHours = 24;

    WorkControl(Voice& voice, io::Scheduler& scheduler, Tell tell);
    WorkControl(const WorkControl&) = delete;
    WorkControl& operator=(const WorkControl&) = delete;

    void add(std::unique_ptr<Work> work); // asked in this order

    WorkAnswer control(Op op, const WorkRef& work, std::optional<base::TimePoint> until = {});

    WorkAnswer controlCommand(Op op, const std::string& command) { return control(op, { command, 0 }); }

    // The install job of the tray app.
    WorkAnswer controlJob(Op op, int job) { return job > 0 ? control(op, { {}, job }) : WorkAnswer{ "no-job" }; }

    void paused(const std::string& command, bool on, const std::string& goingCode); // said by the work: it is so now
    void ended(const WorkRef& work);                                                // its pause ends with it

    base::Json list() const;      // the work under way, waiting or paused: kind, state and `can`
    std::string inTheWay() const; // what a restart waits for

    void setCheckEvery(std::chrono::milliseconds every) { m_checkEvery = every; }

private:
    Work* find(const WorkRef& work) const;
    static WorkAnswer ask(Work* work, Op op, const WorkRef& ref);
    void startLease(const WorkRef& work, std::optional<base::TimePoint> until);
    void expire();

    Voice& m_voice;
    Tell m_tell;
    std::vector<std::unique_ptr<Work>> m_works;
    std::map<std::string, base::TimePoint> m_until; // WorkRef::key -> when that pause ends by itself
    io::Timer m_timer;
    std::chrono::milliseconds m_checkEvery{ 30000 };
};

} // namespace updraft::agent
