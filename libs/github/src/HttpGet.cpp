#include "HttpGet.h"

#include "updraft/base/Redirect.h"
#include "updraft/base/Text.h"

#include <memory>

namespace updraft
{

using Kind = base::Error::Kind;

std::string HttpResult::header(std::string_view name) const
{
    for (const auto& h : headers)
    {
        if (base::Text::lower(h.name) == base::Text::lower(name))
        {
            return h.value;
        }
    }

    return {};
}

namespace
{

bool isRedirect(int status)
{
    return status == 301 || status == 302 || status == 303 || status == 307 || status == 308;
}

// One chain of requests; kept alive by the handlers of the request in flight.
class Get : public std::enable_shared_from_this<Get>
{
public:
    Get(io::HttpClient& client, std::string origin, std::int64_t maxBytes, HttpGet::Done done)
        : m_client(client),
          m_origin(std::move(origin)),
          m_maxBytes(maxBytes),
          m_done(std::move(done))
    {}

    void run(io::HttpRequest request, int hopsLeft)
    {
        m_request = std::move(request);
        m_hopsLeft = hopsLeft;
        m_result = {};
        m_tooLarge = false;
        auto self = shared_from_this();
        io::HttpClient::Handlers h;
        h.onResponse = [self](const io::HttpResponse& r)
        {
            return self->onResponse(r);
        };

        h.onData = [self](std::string_view chunk)
        {
            return self->onData(chunk);
        };

        h.onDone = [self](const base::Error* e)
        {
            self->onDone(e);
        };

        m_client.send(m_request, std::move(h));
    }

private:
    bool onResponse(const io::HttpResponse& r)
    {
        m_response = r;

        const std::string length = r.header("Content-Length");
        if (m_maxBytes > 0 && !length.empty() && std::strtoll(length.c_str(), nullptr, 10) > m_maxBytes)
        {
            return tooLarge();
        }

        return true;
    }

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

    void onDone(const base::Error* e)
    {
        if (m_tooLarge)
        {
            return m_done(base::Error
            {
                Kind::TooLarge,
                "response exceeds " + std::to_string(m_maxBytes) + " bytes"
            });
        }

        if (e)
        {
            return m_done(*e);
        }

        if (isRedirect(m_response.status))
        {
            return redirect();
        }

        m_result.status = m_response.status;
        m_result.headers = m_response.headers;
        m_done(std::move(m_result));
    }

    void redirect()
    {
        const int status = m_response.status;

        if (m_hopsLeft <= 0)
        {
            return m_done(base::Error
            {
                Kind::Http,
                "too many redirects",
                status
            });
        }

        const auto d = base::Redirect::check(m_origin, m_response.url, m_response.header("Location"));

        if (!d.allowed)
        {
            return m_done(base::Error
            {
                Kind::Http,
                d.reason,
                status
            });
        }

        io::HttpRequest next = m_request;
        next.url = d.target;

        if (d.stripAuth)
        {
            next.setHeader("Authorization", "");
        }

        run(std::move(next), m_hopsLeft - 1);
    }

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

} // namespace

void HttpGet::run(io::HttpClient& client, io::HttpRequest request, std::int64_t maxBytes, Done done)
{
    auto get = std::make_shared<Get>(client, request.url, maxBytes, std::move(done));
    get->run(std::move(request), kMaxHops);
}

} // namespace updraft
