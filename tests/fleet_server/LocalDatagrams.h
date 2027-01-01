// +--------------------------------------------------------------------------------------------------+
// | File:        LocalDatagrams.h                                                                    |
// | Description: To this computer only, whatever port the server has here.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/discover/Question.h"
#include "updraft/legacy/BsdDatagrams.h"

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <poll.h>
#endif

using namespace updraft;

// To this computer only, whatever port the server has here.
class LocalDatagrams : public legacy::BsdDatagrams
{
public:
    LocalDatagrams(int port, int* shouts)
        : BsdDatagrams(
              []
              {
                  return true;
              },
              INADDR_LOOPBACK),
          m_port(port),
          m_shouts(shouts)
    {}

    bool shout(const std::string& text, int port) override
    {
        ++*m_shouts;

        return port == discover::Question::kPort && BsdDatagrams::shout(text, m_port);
    }

private:
    int m_port;
    int* m_shouts;
};
