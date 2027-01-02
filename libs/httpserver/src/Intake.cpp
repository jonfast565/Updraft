#include "updraft/httpserver/Intake.h"

#include "BeastRequest.h"
#include "updraft/base/Text.h"
#include "updraft/httpserver/Request.h"
#include "updraft/httpserver/RequestParser.h"

#include <boost/asio/ip/address.hpp>
#include <boost/beast/http/parser.hpp>
#include <boost/beast/http/string_body.hpp>
#include <cctype>

namespace updraft::http
{

void Intake::refuse(int status, const char* message)
{
    m_done = true;

    base::Json body;

    m_responder->sendJson(status, body.set("message", message).set("ok", false));
}

void Intake::feed(const char* data, std::size_t size)
{
    if (m_done)
    {
        return;
    }

    m_buf.append(data, size);

    if (m_buf.size() > m_opt.maxRequest)
    {
        return refuse(413, "request too large");
    }

    // The head is read once it is whole, and the body once that is: reading all of it again with every piece would cost
    // its square.
    if (m_buf.size() < m_whole)
    {
        return;
    }

    if (m_whole == 0)
    {
        const std::size_t end = m_buf.find("\r\n\r\n", m_searched);

        if (end == std::string::npos && m_buf.size() > kMaxHead)
        {
            return refuse(413, "request too large");
        }

        m_searched = m_buf.size() < 3 ? 0 : m_buf.size() - 3;
        m_whole = end == std::string::npos ? 0 : end + 4;
    }

    Request request;

    std::size_t body = 0;
    switch (BeastRequest::parse(m_buf, m_opt.maxRequest, &request, nullptr, &body))
    {
    case RequestParser::State::Incomplete:
        m_whole += m_whole > 0 ? body : 0;
        return;
    case RequestParser::State::Bad:
        return refuse(400, "bad request");
    case RequestParser::State::TooLarge:
        return refuse(413, "request too large");
    case RequestParser::State::Complete:
        break;
    }

    // Only what asks for it in so many words, and sends nothing ahead of the answer.
    request.staysOpen = base::Text::lower(request.header("connection")) == "keep-alive" &&
                        m_buf.size() == m_buf.find("\r\n\r\n") + 4 + request.body.size();

    m_done = true;
    m_buf.clear();
    request.peer = m_peer;
    request.client = m_opt.proxies.client(m_peer, request.header("x-forwarded-for"));
    request.openBefore =
        m_opt.proxies.contains(m_peer) && base::Text::lower(request.header("x-forwarded-proto")) == "http";
    m_handler(m_responder, request);
}

} // namespace updraft::http
