// +--------------------------------------------------------------------------------------------------+
// | File:        WebSocket.h                                                                         |
// | Description: A request that became a WebSocket: whole messages both ways, sent in the order of   |
// |              the calls.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/Export.h"

#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace updraft::http
{

using Headers = std::vector<std::pair<std::string, std::string>>;

// A request that became a WebSocket: whole messages both ways, sent in the order of the calls. Its functions are for
// any thread; its events come on the server's connection thread and must not block.
class UPDRAFT_HTTPSERVER_EXPORT WebSocket
{
public:
    using Message = std::shared_ptr<const std::string>;

    struct Options
    {
        std::size_t maxMessage = 64 * 1024;
        std::chrono::seconds idle{ 100 }; // without a word for this long it is over; it is pinged halfway
        bool binary = false;
        Headers headers{}; // more for the answer that accepts it
    };

    struct Events
    {
        std::function<void()> opened;
        // False: not now. The same message comes again, after resume() or with the next one; little more is read until
        // then.
        std::function<bool(const Message&)> message;
        std::function<void(std::size_t queued)> sent; // a message has gone out; this much is waiting
        std::function<void()> closed;                 // once, however it ended, also when it never opened
    };

    virtual ~WebSocket() = default;
    virtual void send(Message m) = 0;
    virtual void resume() = 0;
    virtual void close(const std::string& why) = 0; // after what was sent
    virtual bool open() const = 0;
    virtual std::size_t queued() const = 0;
};

} // namespace updraft::http
