#pragma once
#include "updraft/httpserver/HttpServer.h"
#include "updraft/live/Parcel.h"

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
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

// One that comes with requests: what is for it waits until it says it has it, and goes out as events or as the answer to
// a request that was held. It has no connection whose end would tell, so it says goodbye, or is gone after a silence.
class HttpSide final : public Side
{
public:
    using Pass = std::function<bool(const Message&)>; // to the other side; false: not now

    HttpSide(std::string link, std::chrono::seconds silence, Pass pass)
        : Side(std::move(link)),
          m_silence(silence),
          m_pass(std::move(pass))
    {}

    ~HttpSide() override;
    void take(const http::ResponderPtr& s, live::Parcel p); // messages from it
    void give(const http::ResponderPtr& s, const live::Parcel& p, bool stream,
              std::chrono::milliseconds hold = kHold); // it asks for messages

    bool ready() const override { return true; }

    void send(const Message& m) override;

    std::size_t queued() const override { return m_bytes; }

    std::deque<Message> unconfirmed() const override { return m_out; }

    void resume() override { progress(); }

    void close(const std::string& why) override;
    void tick(Clock::time_point now) override;

    bool left(Clock::time_point now) const override { return (m_bye && !m_up) || now - m_seen > m_silence; }

    bool saidGoodbye() const override { return m_bye; }

    bool delivered() const override { return false; } // the answer that said so may still be lost

    bool dueSoon() const { return m_poll && m_hold < std::chrono::seconds(1); } // tick() is wanted more often

    static constexpr std::chrono::seconds kHold{ 20 }, kBeat{ 8 };

private:
    static constexpr std::size_t kWindow = 1024 * 1024; // sent as events and not confirmed yet
    bool confirmed(std::uint64_t ack);
    void progress();
    void answerUp();
    void flush();
    live::Parcel next();

    bool allSent() const { return m_next == m_first + m_out.size(); }

    std::chrono::seconds m_silence;
    Pass m_pass;
    std::deque<Message> m_out;                         // not confirmed yet; m_first is the number of the first
    std::uint64_t m_first = 0, m_next = 0, m_most = 0; // the next to send; the end of what was ever sent
    std::size_t m_bytes = 0, m_unconfirmed = 0;        // all of m_out; the part before m_next
    std::deque<Message> m_in;                          // of the request that is held
    std::uint64_t m_taken = 0;
    http::ResponderPtr m_up, m_poll;
    std::shared_ptr<http::Stream> m_stream;
    Clock::time_point m_seen = Clock::now(), m_upSince{}, m_pollSince{}, m_said{};
    std::chrono::milliseconds m_hold = kHold; // how long m_poll may wait
    std::string m_over;
    bool m_bye = false, m_toldOver = false, m_greeted = false, m_streams = false;
};

} // namespace updraft::desk_relay
