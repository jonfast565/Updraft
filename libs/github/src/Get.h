// +--------------------------------------------------------------------------------------------------+
// | File:        Get.h                                                                               |
// | Description: One chain of requests; kept alive by the handlers of the request in flight.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "HttpGet.h"
#include "HttpResult.h"

#include <memory>

namespace updraft
{

// One chain of requests; kept alive by the handlers of the request in flight.
class Get : public std::enable_shared_from_this<Get>
{
    using Kind = base::Error::Kind;

    static bool isRedirect(int status)
    {
        return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
    }

public:
    Get(io::HttpClient& client, std::string origin, std::int64_t maxBytes, HttpGet::Done done)
        : m_client(client),
          m_origin(std::move(origin)),
          m_maxBytes(maxBytes),
          m_done(std::move(done))
    {}

    void run(io::HttpRequest request, int hopsLeft);

private:
    bool onResponse(const io::HttpResponse& r);

    bool onData(std::string_view chunk)
    {
        m_result.body.append(chunk);
        return m_maxBytes > 0 && std::int64_t(m_result.body.size()) > m_maxBytes ? tooLarge() : true;
    }

    bool tooLarge()
    {
        m_tooLarge = true;
        return false;
    }

    void onDone(const base::Error* e);

    void redirect();

    io::HttpClient& m_client;
    std::string m_origin;
    std::int64_t m_maxBytes;
    HttpGet::Done m_done;
    io::HttpRequest m_request;
    io::HttpResponse m_response;
    HttpResult m_result;
    int m_hopsLeft = 0;
    bool m_tooLarge = false;
};

} // namespace updraft
