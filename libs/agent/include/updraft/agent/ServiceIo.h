// +--------------------------------------------------------------------------------------------------+
// | File:        ServiceIo.h                                                                         |
// | Description: What the service runs on, from its host; all of it must outlive the service.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_sessions/SessionAccess.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/Reactor.h"
#include "updraft/manage/Machine.h"

namespace updraft::agent
{

// What the service runs on, from its host; all of it must outlive the service. The reactor is also the engine's
// scheduler. Under Qt: io::QtReactor and io::QtNetwork's client; Qt-free: io::EventLoop and io::CurlHttpClient.
struct ServiceIo
{
    io::Reactor& reactor;
    io::HttpClient& http;
    std::function<bool()> metered;      // empty: never metered
    RelayConnector relay = {};          // empty: no terminals
    manage::Machine::Make machine = {}; // tests: whose services and processes; empty: this one's
};

} // namespace updraft::agent
