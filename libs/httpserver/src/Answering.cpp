#include "Answering.h"

#include "OpenSocket.h"
#include "OpenStream.h"
#include "Peerless.h"
#include "updraft/httpserver/Request.h"
#include "updraft/httpserver/Stream.h"
#include "updraft/httpserver/WebSocket.h"

#ifdef _MSC_VER
#pragma warning(disable : 4702) // unreachable code in the templates of Beast
#endif
#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#ifndef _WIN32
#include <sys/resource.h>
#endif

namespace updraft::http
{

void Answering::writeStreamed(std::string head, Body body)
{
    m_shared->open = false;

    auto notice = [h = std::move(head), b = std::move(body)](Peerless& c) mutable
    {
        c.answer(std::move(h), std::move(b));
    };

    m_h.tell(std::move(notice));
}

std::shared_ptr<Stream> Answering::stream(std::string head)
{
    auto notice = [h = std::move(head)](Peerless& c) mutable
    {
        c.beginStream(std::move(h));
    };

    m_h.tell(std::move(notice));
    return std::make_shared<OpenStream>(m_h);
}

std::shared_ptr<WebSocket> Answering::upgrade(const Request& r, WebSocket::Options o, WebSocket::Events e)
{
    const auto closed = e.closed;

    auto beginSocket = [r, o, e = std::move(e)](Peerless& c) mutable
    {
        c.beginSocket(r, o, std::move(e));
    };

    auto gone = [closed]
    {
        if (closed)
        {
            closed();
        }
    };

    m_h.tellOr(std::move(beginSocket), std::move(gone));
    return std::make_shared<OpenSocket>(m_h);
}

} // namespace updraft::http
