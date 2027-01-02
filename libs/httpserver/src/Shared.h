// +--------------------------------------------------------------------------------------------------+
// | File:        Shared.h                                                                            |
// | Description: What a connection has to say about itself, and what it is to send.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/WebSocket.h"

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <deque>
#include <mutex>
#include <atomic>

namespace updraft::http
{

// What a connection has to say about itself, and what it is to send. It outlives the connection in whoever holds a
// handle.
struct Shared
{
    std::atomic<bool> open{ true };
    std::atomic<bool> stays{ false }; // for another request after this one
    std::atomic<std::size_t> queued{ 0 };
    std::mutex lock;
    std::deque<WebSocket::Message> fresh; // sent, and not seen by the loop yet: asio keeps no order between threads
};

} // namespace updraft::http
