// +--------------------------------------------------------------------------------------------------+
// | File:        RequestLink.h                                                                       |
// | Description: The relay without a WebSocket: one request brings messages (events, or held until   |
// |              there are some), another one takes them there.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/EventLoop.h"
#include "updraft/io/Timer.h"
#include "updraft/io_curl/CurlHttpClient.h"
#include "updraft/live/EventReader.h"
#include "updraft/live/Parcel.h"
#include "updraft/live/Transport.h"

#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>

namespace updraft::desk_net
{

// The relay without a WebSocket: one request brings messages (events, or held until there are some), another one takes
// them there. Both are numbered (live::Parcel), so either may fail and be made again. Loop's thread only.
class RequestLink
{
public:
    struct Options
    {
        std::string url;
        std::string ticket;
        std::string link;
        std::chrono::milliseconds greeting{ 10000 };
    };

    struct Events
    {
        std::function<void()> opened;
        std::function<void(std::string)> received;
        std::function<void(int status)>
            closed; // after opened(): it is over; before: that transport does not work (kInsecure: no TLS)
        std::function<void(std::size_t bytes)> confirmed; // the relay has these
        std::function<void()> said;                       // the goodbye is through
    };

    RequestLink(io::EventLoop& loop, io::HttpClient& http, Options o, Events e);
    ~RequestLink();
    RequestLink(const RequestLink&) = delete;
    RequestLink& operator=(const RequestLink&) = delete;

    static constexpr int kInsecure = -1;
    void open(live::Transport t);
    void send(std::string message);
    void sayGoodbye(); // after what was sent

private:
    using Clock = std::chrono::steady_clock;
    using Call = std::shared_ptr<io::HttpCall>;

    // one request; the handlers of a dropped one find nothing
    struct Answer
    {
        explicit Answer(std::size_t most)
            : events(most)
        {}

        live::EventReader events;
        std::string body;
        int status = 0;
    };

    static constexpr std::chrono::milliseconds kQuiet{ 25000 };
    static constexpr std::chrono::milliseconds kPatience{ 30000 };
    static constexpr std::chrono::milliseconds kLost{ 6000 };
    static constexpr std::chrono::milliseconds kAckEvery{ 8000 };
    static constexpr std::size_t kAckAfter = 128 * 1024;

    io::HttpRequest request(bool stream, const live::Parcel& p) const;
    void drop(Call* call);
    void ask();
    void asked(int status, const std::string& body);
    void heard(const std::string& text);
    void silent();
    void pump();
    void pumped(int status, const std::string& body);
    live::Parcel load() const;
    bool finalStatus(int status);
    std::chrono::milliseconds pause();
    void over(int status);

    io::EventLoop& m_loop;
    io::HttpClient& m_http;
    Options m_opt;
    Events m_events;
    live::Transport m_transport = live::Transport::Events;
    io::Timer m_silence;
    io::Timer m_again;
    io::Timer m_pumpAgain;
    io::Timer m_ack;
    std::shared_ptr<Answer> m_down;
    std::shared_ptr<Answer> m_up;
    Call m_downCall;
    Call m_upCall;
    std::deque<std::string> m_out; // not confirmed; m_sent is the number of the first
    std::uint64_t m_sent = 0;
    std::uint64_t m_got = 0;
    std::size_t m_unsaid = 0; // bytes received that no request has confirmed
    // m_failing: since when; none of it when m_failures is 0
    Clock::time_point m_pumpedAt{};
    Clock::time_point m_failing{};
    int m_failures = 0;
    bool m_open = false;
    bool m_over = false;
    bool m_ackDue = false;
    bool m_carried = false; // the request that is out has messages
    bool m_bye = false;
    std::shared_ptr<int> m_alive = std::make_shared<int>(0);
};

} // namespace updraft::desk_net
