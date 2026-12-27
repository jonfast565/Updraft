// +--------------------------------------------------------------------------------------------------+
// | File:        Peerless.h                                                                          |
// | Description: One connection, whatever it runs on.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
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

// One connection, whatever it runs on. Everything here is on the loop's thread.
class Peerless
{
    using Body = Responder::Connection::Body;

public:
    virtual ~Peerless() = default;
    virtual void answer(std::string head, Body body) = 0;
    virtual void beginStream(std::string head) = 0;
    virtual void beginSocket(const Request& r, WebSocket::Options o, WebSocket::Events e) = 0;
    virtual void takeFresh() = 0;
    virtual void resume() = 0;
    virtual void finish(const std::string& why) = 0; // closes, after what is waiting to be sent
    virtual void drop() = 0;
};

} // namespace updraft::http
