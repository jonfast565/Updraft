// +--------------------------------------------------------------------------------------------------+
// | File:        OpenSocket.h                                                                        |
// | Description: A WebSocket of the Asio server, as its users hold it.                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Handle.h"
#include "Peerless.h"

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>

namespace updraft::http
{

class OpenSocket final : public WebSocket
{
public:
    explicit OpenSocket(Handle h)
        : m_h(std::move(h))
    {}

    void send(Message m) override { m_h.send(std::move(m)); }

    void resume() override
    {
        const auto notice = [](Peerless& c)
        {
            c.resume();
        };

        m_h.tell(notice);
    }

    void close(const std::string& why) override { m_h.close(why); }

    bool open() const override { return m_h.open(); }

    std::size_t queued() const override { return m_h.queued(); }

private:
    Handle m_h;
};

} // namespace updraft::http
