// +--------------------------------------------------------------------------------------------------+
// | File:        RestartKeeper.h                                                                     |
// | Description: A planned restart (fleet::RestartPlan) with a timer of its own, which looks every   |
// |              few seconds while there is one.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/fleet/RestartPlan.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"

#include <string>

namespace updraft::agent
{

// A planned restart (fleet::RestartPlan) with a timer of its own, which looks every few seconds while there is one.
class UPDRAFT_AGENT_EXPORT RestartKeeper : public fleet::RestartPlan
{
public:
    RestartKeeper(io::Scheduler& scheduler, const RestartConfig& config, bool root, Host host);

    bool start(const std::string& id, const std::string& by);
    void resume(const std::string& stateJson);

private:
    void watch();

    io::Timer m_timer;
};

} // namespace updraft::agent
