// +--------------------------------------------------------------------------------------------------+
// | File:        SocketSide.h                                                                        |
// | Description: A client that said which one it is answers the first word with an empty message.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Side.h"
#include "updraft/httpserver/WebSocket.h"

#include <deque>
#include <memory>
#include <string>

namespace updraft::desk_relay
{

// A client that said which one it is answers the first word with an empty message. Until then nothing is sent to it: a
// proxy may have accepted the WebSocket and pass nothing on.
class SocketSide final : public Side
{
public:
    using Side::Side;
    std::shared_ptr<http::WebSocket> socket;
    bool heard = false;
    std::deque<Message> backlog; // what the client's attempt before this one left; sent once it was heard

    std::deque<Message> unconfirmed() const override { return backlog; }

    bool ready() const override { return socket && (heard || link.empty()); }

    void send(const Message& m) override { socket->send(m); }

    std::size_t queued() const override { return socket->queued(); }

    void resume() override
    {
        if (socket)
        {
            socket->resume();
        }
    }

    void close(const std::string& why) override
    {
        if (socket)
        {
            socket->close(why);
        }
    }
};

} // namespace updraft::desk_relay
