// +--------------------------------------------------------------------------------------------------+
// | File:        Receiver.h                                                                          |
// | Description: A webhook receiver: answers with the next status of its script (the last one        |
// |              repeats) and keeps what it was sent.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "support/TestHttpServer.h"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>

using namespace updraft;

// A webhook receiver: answers with the next status of its script (the last one repeats) and keeps what it was sent.
class Receiver
{
public:
    explicit Receiver(std::vector<int> statuses, std::string location = {})
        : m_statuses(std::move(statuses)),
          m_location(std::move(location)),
          m_server(
              [this](const std::shared_ptr<test::TestHttpServer::Connection>& c, const test::TestHttpServer::Request& r)
              {
                  m_got.push_back(r);

                  const int status = m_statuses[std::min(m_got.size(), m_statuses.size()) - 1];

                  if (status == 0)
                  {
                      return; // silence
                  }

                  c->write(test::TestHttpServer::statusLine(status) +
                           (m_location.empty() ? "" : "Location: " + m_location + "\r\n") +
                           "Content-Length: 0\r\nConnection: close\r\n\r\n");
                  c->close();
              })
    {
        REQUIRE(m_server.start());
    }

    std::string url() const { return m_server.baseUrl() + "hook"; }

    std::vector<test::TestHttpServer::Request> got()
    {
        std::lock_guard lock(m_server.mutex());

        return m_got;
    }

private:
    std::vector<int> m_statuses;
    std::string m_location;
    std::vector<test::TestHttpServer::Request> m_got;
    test::TestHttpServer m_server;
};
