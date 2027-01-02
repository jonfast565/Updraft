// +--------------------------------------------------------------------------------------------------+
// | File:        OneRequest.h                                                                        |
// | Description: One request that the calling thread waits for, on a loop of its own: for work that  |
// |              has a thread to itself and asks rarely.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/EventLoop.h"
#include "updraft/io/HttpRequest.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/io_curl/Export.h"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

namespace updraft::io
{

// One request that the calling thread waits for, on a loop of its own: for work that has a thread to itself and asks
// rarely. Used once. Nothing is shared between threads.
class UPDRAFT_IO_CURL_EXPORT OneRequest
{
public:
    struct Answer
    {
        int status = 0; // 0 = no whole answer came
        std::string body;
        bool insecure = false; // no secure connection: the certificate is not trusted
        bool timedOut = false;
    };

    // `caFile`: PEM, trusted instead of the system's certificates; "" = the system's.
    explicit OneRequest(const std::string& caFile = {});
    Answer run(HttpRequest request, std::size_t maxAnswer); // a longer one is no answer

    CurlHttpClient& client() { return m_http; }

private:
    void done(bool failed);

    EventLoop m_loop;
    CurlHttpClient m_http;
    std::shared_ptr<HttpCall> m_call;
    Answer m_answer;
    bool m_finished = false;
    bool m_failed = false;
};

} // namespace updraft::io
