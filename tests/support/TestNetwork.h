#pragma once
// The network stack an agent under test gets, as the apps give it one: curl on the suite's loop (TestLoop), with the
// config's proxy. A GUI suite includes tests/gui/support/GuiTestNetwork.h first instead, on the Qt loop.
#include "TestLoop.h"
#include "updraft/agent/AgentService.h"
#include "updraft/io_curl/CurlHttpClient.h"

namespace updraft::test
{

class TestNetwork
{
public:
    explicit TestNetwork(const agent::AgentConfig& config)
    {
        TestLoop::install();

        if (const auto px = agent::AgentService::proxyFor(config))
        {
            m_curl.setProxy(*px);
        }
    }

    io::Reactor& reactor() { return TestLoop::loop(); }

    io::Scheduler& scheduler() { return TestLoop::loop(); }

    io::HttpClient& http() { return m_curl; }

private:
    io::CurlHttpClient m_curl{ TestLoop::loop() };
};

} // namespace updraft::test
