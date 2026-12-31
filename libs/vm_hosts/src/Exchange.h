// +--------------------------------------------------------------------------------------------------+
// | File:        Exchange.h                                                                          |
// | Description: One request on a loop of its own: there are few calls, and nothing is shared        |
// |              between threads.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/EventLoop.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/vm_hosts/ProxmoxApi.h"

#include <memory>

namespace updraft::vm_hosts
{

// One request on a loop of its own: there are few calls, and nothing is shared between threads.
class Exchange
{
public:
    explicit Exchange(const std::string& caFile)
        : m_http(m_loop)
    {
        if (!caFile.empty())
        {
            m_http.setCaFile(caFile);
        }
    }

    ProxmoxApi::Answer run(io::HttpRequest request);

private:
    bool take(std::string_view chunk);

    void done(bool failed)
    {
        m_failed = failed;
        m_finished = true;
        m_loop.stop();
    }

    io::EventLoop m_loop;
    io::CurlHttpClient m_http;
    std::shared_ptr<io::HttpCall> m_call;
    std::string m_body;
    int m_status = 0;
    bool m_finished = false;
    bool m_failed = false;
};

} // namespace updraft::vm_hosts
