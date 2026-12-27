// +--------------------------------------------------------------------------------------------------+
// | File:        OpenStream.h                                                                        |
// | Description: A response that stays open on the Asio server and is sent piece by piece.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Handle.h"
#include "updraft/httpserver/Stream.h"

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>

namespace updraft::http
{

class OpenStream final : public Stream
{
public:
    explicit OpenStream(Handle h)
        : m_h(std::move(h))
    {}

    void send(std::string bytes) override
    {
        if (!bytes.empty())
        {
            m_h.send(std::make_shared<const std::string>(std::move(bytes)));
        }
    }

    void close() override { m_h.close({}); }

    bool open() const override { return m_h.open(); }

    std::size_t queued() const override { return m_h.queued(); }

private:
    Handle m_h;
};

} // namespace updraft::http
