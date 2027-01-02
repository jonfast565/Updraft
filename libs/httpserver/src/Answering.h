// +--------------------------------------------------------------------------------------------------+
// | File:        Answering.h                                                                         |
// | Description: The server's end of one request: answers it, keeps a stream open or turns it into a |
// |              WebSocket.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Handle.h"
#include "Peerless.h"
#include "Shared.h"
#include "updraft/httpserver/Request.h"
#include "updraft/httpserver/Responder.h"

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>

namespace updraft::http
{

class Answering final : public Responder::Connection
{
    using Body = Responder::Connection::Body;

public:
    Answering(Handle h, std::shared_ptr<Shared> s)
        : m_h(std::move(h)),
          m_shared(std::move(s))
    {}

    void write(std::string bytes) override { writeStreamed(std::move(bytes), {}); }

    void writeStreamed(std::string head, Body body) override;

    void abort() override
    {
        const auto notice = [](Peerless& c)
        {
            c.drop();
        };

        m_h.tell(notice);
    }

    bool open() const override { return m_h.open(); }

    bool stays() const override { return m_shared->stays; }

    std::shared_ptr<Stream> stream(std::string head) override;

    std::shared_ptr<WebSocket> upgrade(const Request& r, WebSocket::Options o, WebSocket::Events e) override;

private:
    Handle m_h;
    std::shared_ptr<Shared> m_shared;
};

} // namespace updraft::http
