// +--------------------------------------------------------------------------------------------------+
// | File:        HubLine.h                                                                           |
// | Description: One client on the live hub: its socket, stream or waiting poll, and what it has     |
// |              been told.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/live/News.h"
#include "updraft/live_server/Hub.h"

#ifndef _WIN32
#include <sys/resource.h>
#endif

namespace updraft::live
{

struct HubLine
{
    using Clock = std::chrono::steady_clock;

    Hub::Who who;
    Transport transport = Transport::Poll;
    std::shared_ptr<http::WebSocket> socket;
    std::shared_ptr<http::Stream> stream;
    http::ResponderPtr answer;          // a poll's
    std::shared_ptr<const Hello> hello; // null: a WebSocket that has not said it yet
    Topics told;
    std::string key;
    bool due = false;
    bool greeted = false;
    Clock::time_point since = Clock::now();
    Clock::time_point last{};
    Clock::time_point beat = Clock::now();

    bool open() const { return socket ? socket->open() : stream ? stream->open() : answer && answer->connected(); }

    std::size_t queued() const { return socket ? socket->queued() : stream ? stream->queued() : 0; }

    void say(const News& n);

    void end(const std::string& why);
};

} // namespace updraft::live
