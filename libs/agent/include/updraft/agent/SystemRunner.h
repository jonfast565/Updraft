// +--------------------------------------------------------------------------------------------------+
// | File:        SystemRunner.h                                                                      |
// | Description: Has SystemKeeper look at the machine at start, every half hour and on request, one  |
// |              pass at a time.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// When SystemKeeper looks at the machine: at the start, every half hour, and when asked. On a worker thread, one pass
// at a time.

#include "updraft/agent/Export.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"
#include "updraft/machine_facts/BackgroundFact.h"
#include "updraft/machine_facts/SystemRecordFile.h"

#include <atomic>
#include <functional>
#include <string>

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT SystemRunner
{
public:
    using Make = std::function<SystemKeeper(const SystemKeeper::Cancelled&)>; // on the worker, for one pass
    static constexpr std::chrono::minutes kEvery{ 30 };

    SystemRunner(io::Scheduler& scheduler, SystemKeeper::Wish wish, Make make, std::function<void()> done);
    void look(); // now, or once more after the pass that is running

    void setOnTrial(bool on) { m_onTrial = on; } // for the passes that begin from now on

    bool busy() const { return m_fact.running(); }

    const SystemItems& wished() const { return m_wish.items; }

    const std::optional<SystemKeeper::Outcome>& last() const { return m_fact.last(); }

private:
    void ended();
    SystemKeeper::Wish m_wish;
    std::function<void()> m_done;
    std::atomic<bool> m_onTrial;
    bool m_again = false;
    io::Timer m_timer;
    BackgroundFact<SystemKeeper::Outcome> m_fact; // last: its worker uses the others
};

} // namespace updraft::agent
