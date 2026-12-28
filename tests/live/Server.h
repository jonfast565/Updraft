// +--------------------------------------------------------------------------------------------------+
// | File:        Server.h                                                                            |
// | Description: A server whose topics' versions the test sets.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/live_server/Hub.h"

#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

using namespace updraft;
using namespace updraft::live;

// A server whose topics' versions the test sets.
class Server
{
public:
    explicit Server(Hub::Options o = {}, std::uint16_t port = 0)
        : m_options(std::move(o))
    {
        start(port);
    }

    ~Server() { stop(); }

    void start(std::uint16_t port = 0);

    void stop()
    {
        m_http.reset();
        hub.reset();
    }

    std::uint16_t port() const { return m_http->port(); }

    std::string url() const { return "http://127.0.0.1:" + std::to_string(port()) + "/live"; }

    void set(const std::string& topic, const std::string& version);

    void offer(std::vector<Transport> t) { m_options.offers = std::move(t); } // from the next start on

    void allow(bool on)
    {
        {
            const std::lock_guard guard(m_lock);

            m_allowed = on;
        }

        hub->changed("test");
    }

    std::unique_ptr<Hub> hub;
    // refuseSockets: the status they get
    std::atomic<int> refuseSockets{ 0 };
    std::atomic<int> status{ 0 };
    std::atomic<int> asked{ 0 };
    std::atomic<bool> mute{ false }; // a proxy that keeps what a stream says to itself
    std::chrono::milliseconds apart{ 0 };

private:
    void handle(const http::ResponderPtr& s, const http::Request& r);

    Hub::Options m_options;
    std::mutex m_lock;
    Topics m_versions;
    bool m_allowed = true;
    std::vector<std::shared_ptr<http::Stream>> m_muted;
    std::unique_ptr<http::HttpServer> m_http;
};
