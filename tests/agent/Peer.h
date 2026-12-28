// +--------------------------------------------------------------------------------------------------+
// | File:        Peer.h                                                                              |
// | Description: A peer that misbehaves in one way, and remembers what it was asked and with which   |
// |              headers.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TestHttpServer.h"

#include <doctest/doctest.h>

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace updraft;

// A peer that misbehaves in one way, and remembers what it was asked and with which headers.
class Peer
{
public:
    enum class Mode
    {
        Missing,
        WrongBytes,
        TooLong,
        Redirect,
        Silent,
        Crawl,
        Good
    };

    explicit Peer(Mode m, std::string bytes = {}, std::string elsewhere = {})
        : m_mode(m),
          m_bytes(std::move(bytes)),
          m_elsewhere(std::move(elsewhere))
    {
        REQUIRE(m_server.start());
    }

    std::string url() const
    {
        const std::string baseUrl = m_server.baseUrl();

        return baseUrl.substr(0, baseUrl.size() - 1);
    }

    std::vector<updraft::test::TestHttpServer::Request> asked()
    {
        const std::lock_guard guard(m_server.mutex());

        return m_asked;
    }

private:
    using Conn = std::shared_ptr<updraft::test::TestHttpServer::Connection>;

    void answer(const Conn& c, const updraft::test::TestHttpServer::Request& q);

    void drip(const Conn& c, std::size_t at);

    Mode m_mode;
    std::string m_bytes;
    std::string m_elsewhere;
    std::vector<updraft::test::TestHttpServer::Request> m_asked;
    updraft::test::TestHttpServer m_server
    {
        [this](const Conn& c, const updraft::test::TestHttpServer::Request& q)
        {
            answer(c, q);
        }
    };
};
