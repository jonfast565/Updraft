// +--------------------------------------------------------------------------------------------------+
// | File:        Gate.h                                                                              |
// | Description: The loop as seen from other threads.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <mutex>

namespace updraft::http
{

namespace asio = boost::asio;

// The loop as seen from other threads. Once the server shuts down it is gone, and what they still say is dropped.
struct Gate
{
    std::mutex lock;
    asio::io_context* io = nullptr;

    template <class F>
    void post(F f)
    {
        const std::lock_guard guard(lock);

        if (io)
        {
            asio::post(*io, std::move(f));
        }
    }
};

} // namespace updraft::http
