// +--------------------------------------------------------------------------------------------------+
// | File:        Side.h                                                                              |
// | Description: One end of a session at the relay, however it is connected.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/WebSocket.h"
#include "updraft/live/Parcel.h"

#include <chrono>
#include <deque>
#include <string>

namespace updraft::desk_relay
{

using Clock = std::chrono::steady_clock;
using Message = http::WebSocket::Message;

// One end of a session at the relay, however it is connected. Everything happens under the relay's lock.
class Side
{
public:
    explicit Side(std::string link)
        : link(std::move(link))
    {}

    virtual ~Side() = default;
    const std::string link;         // which client it is; empty for one from before there were other transports
    bool held = false;              // it has a message that the other side could not take
    virtual bool ready() const = 0; // messages reach it for certain
    virtual void send(const Message& m) = 0;
    virtual std::size_t queued() const = 0;
    virtual void resume() = 0; // the other side can take more
    virtual void close(const std::string& why) = 0;

    virtual void tick(Clock::time_point) {}

    virtual bool left(Clock::time_point) const { return false; }

    virtual bool saidGoodbye() const { return false; }

    virtual bool delivered() const { return true; } // after close(): nothing is left to hand over

    virtual std::deque<Message> unconfirmed() const { return {}; } // for whoever takes its place
};

} // namespace updraft::desk_relay
