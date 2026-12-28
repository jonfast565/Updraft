// +--------------------------------------------------------------------------------------------------+
// | File:        GuiTestNetwork.h                                                                    |
// | Description: The network an agent under test gets on the Qt loop: Qt's own HTTP, or curl when    |
// |              the environment asks for it.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The network stack an agent under test gets in a Qt suite, on the Qt loop as the tray app runs it: Qt's
// QNetworkAccessManager, or curl on io::QtReactor with UPDRAFT_TEST_HTTP=curl. The std suites use
// tests/support/TestNetwork.h.
#include "updraft/agent/AgentService.h"
#include "updraft/io/QtNetwork.h"
#include "updraft/io/QtReactor.h"
#include "updraft/io_curl/CurlHttpClient.h"

#include <cstdlib>
#include <cstring>
#include <memory>

namespace updraft::test
{

class TestNetwork
{
public:
    explicit TestNetwork(const agent::AgentConfig& config)
    {
        if (const auto px = agent::AgentService::proxyFor(config))
        {
            m_net.setProxy(*px);

            if (m_curl)
            {
                m_curl->setProxy(*px);
            }
        }
    }

    io::Reactor& reactor() { return m_reactor; }

    io::Scheduler& scheduler() { return m_net.scheduler(); }

    io::HttpClient& http() { return m_curl ? *m_curl : m_net.http(); }

private:
    static bool wantsCurl()
    {
        const char* v = std::getenv("UPDRAFT_TEST_HTTP");

        return v && std::strcmp(v, "curl") == 0;
    }

    io::QtNetwork m_net;
    io::QtReactor m_reactor;
    std::unique_ptr<io::CurlHttpClient> m_curl =
        wantsCurl() ? std::make_unique<io::CurlHttpClient>(m_reactor) : nullptr;
};

} // namespace updraft::test
