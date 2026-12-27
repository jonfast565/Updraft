// +--------------------------------------------------------------------------------------------------+
// | File:        Meanwhile.h                                                                         |
// | Description: While a session runs, whatever waits for the network lets the system and the person |
// |              go on, and stops when the session is over.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Host.h"

namespace updraft::legacy
{

// While a session runs, whatever waits for the network lets the system and the person go on, and stops when the session
// is over.
class Meanwhile
{
public:
    Meanwhile(Host& host, std::function<bool()> goOn)
        : m_host(host)
    {
        host.during(std::move(goOn));
    }

    ~Meanwhile() { m_host.during({}); }

    Meanwhile(const Meanwhile&) = delete;
    Meanwhile& operator=(const Meanwhile&) = delete;

private:
    Host& m_host;
};

} // namespace updraft::legacy
