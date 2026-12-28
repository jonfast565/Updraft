#include "Get.h"

#include "updraft/base/Redirect.h"

#include <cstdlib>

namespace updraft
{

void Get::run(io::HttpRequest request, int hopsLeft)
{
    m_request = std::move(request);
    m_hopsLeft = hopsLeft;
    m_result = {};
    m_tooLarge = false;

    auto self = shared_from_this();
    io::HttpClient::Handlers handlers;

    handlers.onResponse = [self](const io::HttpResponse& r)
    {
        return self->onResponse(r);
    };

    handlers.onData = [self](std::string_view chunk)
    {
        return self->onData(chunk);
    };

    handlers.onDone = [self](const base::Error* e)
    {
        self->onDone(e);
    };

    m_client.send(m_request, std::move(handlers));
}

bool Get::onResponse(const io::HttpResponse& r)
{
    m_response = r;

    const std::string length = r.header("Content-Length");
    if (m_maxBytes > 0 && !length.empty() && std::strtoll(length.c_str(), nullptr, 10) > m_maxBytes)
    {
        return tooLarge();
    }

    return true;
}

void Get::onDone(const base::Error* e)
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

void Get::redirect()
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

    const auto checked = base::Redirect::check(m_origin, m_response.url, m_response.header("Location"));

    if (!checked.allowed)
    {
        return m_done(base::Error
        {
            Kind::Http,
            checked.reason,
            status
        });
    }

    io::HttpRequest next = m_request;
    next.url = checked.target;

    if (checked.stripAuth)
    {
        next.setHeader("Authorization", "");
    }

    run(std::move(next), m_hopsLeft - 1);
}

} // namespace updraft
