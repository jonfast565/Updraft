// +--------------------------------------------------------------------------------------------------+
// | File:        AgentIo.h                                                                           |
// | Description: What the engine runs on, from its host: both must outlive the engine.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_sessions/SessionAccess.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/Reactor.h"
#include "updraft/manage/Machine.h"

#include <functional>

namespace updraft::agent
{

// What the engine runs on, from its host: both must outlive the engine. Under a Qt event loop io::QtNetwork provides
// them; a Qt-free host gives an io::EventLoop and a curl client.
struct AgentIo
{
    io::HttpClient& http;
    io::Scheduler& scheduler;      // the engine's thread
    std::function<bool()> metered; // whether the connection is metered now; empty: never
    RelayConnector
        // how to join the fleet server's relay for a terminal, or for services and logs; empty: none of them
        relay = {};
    io::Reactor* reactor =
        nullptr; // the same thread's, for the boot helper's socket; none: this agent has no boot helper
    manage::Machine::Make machine = {}; // tests: whose services and processes; empty: this one's
};

} // namespace updraft::agent
