// +--------------------------------------------------------------------------------------------------+
// | File:        HttpSide.h                                                                          |
// | Description: One that comes with requests: what is for it waits until it says it has it, and     |
// |              goes out as events or as the answer to a request that was held.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Side.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver/Stream.h"
#include "updraft/httpserver/WebSocket.h"
#include "updraft/live/Parcel.h"
#include "updraft/model/LineProof.h"

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace updraft::desk_relay
{

// One that comes with requests: what is for it waits until it says it has it, and goes out as events or as the answer
// to a request that was held. It has no connection whose end would tell, so it says goodbye, or is gone after a
// silence. An old client's may also open a line that stays (offer()): a third carrier for the same numbered messages,
// so it can change from requests to the line and back in the middle of a session and nothing is lost or comes twice.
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

    // The line counts from the first good frame that comes over it; what a proxy only seems to let through never does.
    // `id`: which line, as an older one may still have something to say.
    void offer(std::shared_ptr<http::WebSocket> socket, LineProof proof, int id);
    void heard(int id, const Message& frame);
    void lost(int id);

    bool ready() const override { return true; }

    void send(const Message& m) override;

    std::size_t queued() const override { return m_bytes; }

    std::deque<Message> unconfirmed() const override { return m_out; }

    void resume() override
    {
        progress();
        flush();
    }

    void close(const std::string& why) override;
    void tick(Clock::time_point now) override;

    bool left(Clock::time_point now) const override { return (m_bye && !m_up) || now - m_seen > m_silence; }

    bool saidGoodbye() const override { return m_bye; }

    bool delivered() const override { return false; } // the answer that said so may still be lost

    bool dueSoon() const { return m_poll && m_hold < std::chrono::seconds(1); } // tick() is wanted more often

    static constexpr std::chrono::seconds kHold{ 20 };
    static constexpr std::chrono::seconds kBeat{ 8 };

private:
    static constexpr std::size_t kWindow = 1024 * 1024; // sent as events and not confirmed yet

    struct Line
    {
        std::shared_ptr<http::WebSocket> socket;
        LineProof proof;
        int id = 0;
        Clock::time_point proven{};
        bool up = false;
    };

    void hang(const char* why); // ends the line, not the session
    bool takeFrom(live::Parcel p);
    void say(const live::Parcel& p);
    void again(); // another carrier: what the one before may have lost

    bool carried() const { return m_line && m_line->up; }

    static constexpr std::size_t kHeldMost = 8 * 1024 * 1024; // of messages the other side does not take
    bool confirmed(std::uint64_t ack);
    void progress();
    void answerUp();
    void flush();
    live::Parcel next();

    bool allSent() const { return m_next == m_first + m_out.size(); }

    std::chrono::seconds m_silence;
    Pass m_pass;
    std::deque<Message> m_out; // not confirmed yet; m_first is the number of the first
    // the next to send; the end of what was ever sent
    std::uint64_t m_first = 0;
    std::uint64_t m_next = 0;
    std::uint64_t m_most = 0;
    // all of m_out; the part before m_next
    std::size_t m_bytes = 0;
    std::size_t m_unconfirmed = 0;
    std::deque<Message> m_in; // of the request that is held
    std::uint64_t m_taken = 0;
    http::ResponderPtr m_up;
    http::ResponderPtr m_poll;
    std::shared_ptr<http::Stream> m_stream;
    std::optional<Line> m_line;
    std::uint64_t m_told = 0; // of m_taken, over the line
    Clock::time_point m_seen = Clock::now();
    Clock::time_point m_upSince{};
    Clock::time_point m_pollSince{};
    Clock::time_point m_said{};
    std::chrono::milliseconds m_hold = kHold; // how long m_poll may wait
    std::string m_over;
    bool m_bye = false;
    bool m_toldOver = false;
    bool m_greeted = false;
    bool m_streams = false;
};

} // namespace updraft::desk_relay
