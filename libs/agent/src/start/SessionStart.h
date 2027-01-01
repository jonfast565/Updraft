// +--------------------------------------------------------------------------------------------------+
// | File:        SessionStart.h                                                                      |
// | Description: Screen, terminal and tools, live.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PartContext.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent_sessions/SessionAccess.h"
#include "updraft/manage/Machine.h"

#include <memory>

namespace updraft::agent
{

class LiveSessions;
class MachineFiles;

// Screen, terminal and tools, live.
class SessionStart
{
public:
    static void start(const PartContext& c, std::unique_ptr<LiveSessions>& part, TrustKeeper& trust,
                      const RelayConnector& relay, const manage::Machine::Make& machine, MachineFiles* files);
};

} // namespace updraft::agent
