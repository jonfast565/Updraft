// +--------------------------------------------------------------------------------------------------+
// | File:        AdminLoop.h                                                                         |
// | Description: The admin API on an event loop of its own, so that a few requests can be under way  |
// |              at once.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/results/Collector.h"

#include <algorithm>
#include <cstdio>
#include <memory>
#include <set>

using namespace updraft;

// The admin API on an event loop of its own, so that a few requests can be under way at once.
class AdminLoop
{
public:
    AdminLoop(std::string server, std::string token)
        : m_client(m_loop),
          m_server(std::move(server)),
          m_token(std::move(token))
    {
        m_server.resize(std::min(m_server.size(), m_server.find_first_of("?#")));

        while (!m_server.empty() && m_server.back() == '/')
        {
            m_server.pop_back();
        }
    }

    ~AdminLoop()
    {
        for (const auto& c : m_calls)
        {
            c->abort();
        }
    }

    io::EventLoop& loop() { return m_loop; }

    results::Collector::Get get();

private:
    io::EventLoop m_loop;
    io::CurlHttpClient m_client;
    std::string m_server;
    std::string m_token;
    std::set<std::shared_ptr<io::HttpCall>> m_calls;
};
