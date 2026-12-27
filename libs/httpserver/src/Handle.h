// +--------------------------------------------------------------------------------------------------+
// | File:        Handle.h                                                                            |
// | Description: How the rest of the program holds a connection: it keeps nothing of the loop alive. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Gate.h"
#include "Peerless.h"
#include "Shared.h"
#include "updraft/httpserver/WebSocket.h"

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>

namespace updraft::http
{

// How the rest of the program holds a connection: it keeps nothing of the loop alive.
class Handle
{
public:
    Handle(std::shared_ptr<Gate> gate, std::weak_ptr<Peerless> c, std::shared_ptr<Shared> shared)
        : m_gate(std::move(gate)),
          m_c(std::move(c)),
          m_shared(std::move(shared))
    {}

    template <class F>
    void tell(F f) const
    {
        auto path = [c = m_c, f = std::move(f)]() mutable
        {
            if (const auto alive = c.lock())
            {
                f(*alive);
            }
        };

        m_gate->post(std::move(path));
    }

    // As tell(), or `gone` when the connection ended first.
    template <class F, class G>
    void tellOr(F f, G gone) const
    {
        auto path = [c = m_c, f = std::move(f), g = std::move(gone)]() mutable
        {
            if (const auto alive = c.lock())
            {
                f(*alive);
            }
            else
            {
                g();
            }
        };

        m_gate->post(std::move(path));
    }

    void send(WebSocket::Message m) const;

    void close(const std::string& why) const
    {
        auto notice = [why](Peerless& c)
        {
            c.finish(why);
        };

        tell(std::move(notice));
    }

    bool open() const { return m_shared->open; }

    std::size_t queued() const { return m_shared->queued; }

private:
    std::shared_ptr<Gate> m_gate;
    std::weak_ptr<Peerless> m_c;
    std::shared_ptr<Shared> m_shared;
};

} // namespace updraft::http
