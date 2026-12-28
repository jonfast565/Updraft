// +--------------------------------------------------------------------------------------------------+
// | File:        LooseRelay.h                                                                        |
// | Description: A relay that hands the same commands to whoever reports, whatever they say: what a  |
// |              real one refuses to store.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TestHttpServer.h"
#include "updraft/base/Text.h"

#include <cstring>
#include <mutex>

using namespace updraft;

// A relay that hands the same commands to whoever reports, whatever they say: what a real one refuses to store.
class LooseRelay
{
public:
    bool start() { return m_server.start(); }

    std::string url() const { return m_server.baseUrl() + "v1/report"; }

    void offer(const std::string& envelope)
    {
        const std::lock_guard<std::mutex> lock(m_server.mutex());

        m_envelopes.push_back(envelope);
    }

    std::string received()
    {
        const std::lock_guard<std::mutex> lock(m_server.mutex());

        return m_received;
    }

    int asked()
    {
        const std::lock_guard<std::mutex> lock(m_server.mutex());

        return m_asked;
    }

private:
    std::vector<std::string> m_envelopes;
    std::string m_received;
    int m_asked = 0;
    test::TestHttpServer m_server
    {
        [this](const std::shared_ptr<test::TestHttpServer::Connection>& c, const test::TestHttpServer::Request& r)
        {
            m_received += r.body + "\n";
            ++m_asked;

            const std::string body = "{\"ok\":true,\"commands\":[" + base::Text::join(m_envelopes, ",") + "]}";

            c->write(test::TestHttpServer::statusLine(200) + "Content-Type: application/json\r\nContent-Length: " +
                     std::to_string(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
            c->close();
        }
    };
};
