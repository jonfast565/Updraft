#include "updraft/io_curl/OneRequest.h"

#include <utility>

namespace updraft::io
{

OneRequest::OneRequest(const std::string& caFile)
    : m_http(m_loop)
{
    if (!caFile.empty())
    {
        m_http.setCaFile(caFile);
    }
}

OneRequest::Answer OneRequest::run(HttpRequest request, std::size_t maxAnswer)
{
    HttpClient::Handlers handlers;

    handlers.onResponse = [this](const HttpResponse& head)
    {
        m_answer.status = head.status;
        return true;
    };

    handlers.onData = [this, maxAnswer](std::string_view chunk)
    {
        if (m_answer.body.size() + chunk.size() > maxAnswer)
        {
            return false;
        }

        m_answer.body.append(chunk);
        return true;
    };

    handlers.onDone = [this](const base::Error* e)
    {
        done(e != nullptr);
    };

    m_call = m_http.send(std::move(request), std::move(handlers));

    if (!m_finished)
    {
        m_loop.run();
    }

    if (!m_failed)
    {
        return std::move(m_answer);
    }

    return { 0, {}, m_call && m_call->insecure(), m_call && m_call->timedOut() };
}

void OneRequest::done(bool failed)
{
    m_failed = failed;
    m_finished = true;
    m_loop.stop();
}

} // namespace updraft::io
