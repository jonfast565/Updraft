// +--------------------------------------------------------------------------------------------------+
// | File:        Line.h                                                                              |
// | Description: The client's end of the live channel.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/HttpCall.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/Timer.h"
#include "updraft/live/Export.h"
#include "updraft/live/Hello.h"
#include "updraft/live/Transport.h"
#include "updraft/live/Transports.h"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace updraft::ws
{

class Client;

}

namespace updraft::live
{

// The client's end of the live channel. It tries the transports from the best down: a WebSocket, then server-sent
// events, then a request the server holds until there is news. It stays with the first that brings a word from the
// server and tries the better ones again later. A line that breaks is opened again, later and later while that fails.
// Everything is on the scheduler's thread.
class UPDRAFT_LIVE_EXPORT Line
{
public:
    using Clock = std::chrono::steady_clock;
    using Ms = std::chrono::milliseconds;

    struct Options
    {
        std::string url; // http(s)://.../live, for all three
        std::string token;
        std::string userAgent = "Updraft";
        std::function<std::string(const std::string& method, const std::string& url, const std::string& body)>
            authorization; // in place of `token`: made anew for each request
        std::vector<std::pair<std::string, std::string>> headers;
        std::vector<Transport> transports = Transports::all(); // what this client may use, best first
        std::string caFile;                                    // tests
        Ms greeting = std::chrono::seconds(10); // without a word for this long after connecting: try the next one
        Ms quiet = std::chrono::seconds(70);    // no news and no sign of life: it is broken
        Ms retry = std::chrono::seconds(2);     // after a failure, doubled up to longestRetry
        Ms longestRetry = std::chrono::minutes(5);
        Ms healthy = std::chrono::seconds(20); // open for this long, then cut (a proxy): no failure
        Ms better = std::chrono::minutes(30);  // on a lesser transport: try the better ones again after this
    };

    struct Hooks
    {
        std::function<base::Json::Object()> about; // what goes into the hello besides the topics; may be empty
        std::function<void(const Topics& changed, Ms after)> news;
        std::function<void(bool up)> changed; // the server has been heard on this line, or the line broke; may be empty
        std::function<void(int status)> refused; // 401 or 403; it goes on trying, ever more slowly; may be empty
        std::function<void()> unanswered;        // nobody was there, however it was tried; may be empty
        std::function<bool()> allowed;           // false: not now (a metered connection); may be empty
    };

    Line(io::Scheduler& scheduler, io::HttpClient& http, Options options, Hooks hooks);
    ~Line();
    Line(const Line&) = delete;
    Line& operator=(const Line&) = delete;

    // The topics to hear of. One that stays keeps the version it was last told.
    void watch(const std::vector<std::string>& topics);
    void start();
    void stop();
    void again(); // at once and from the start: the network is another one, or the server is somewhere else

    bool up() const { return m_up; }

    std::optional<Transport> transport() const { return m_up ? std::optional(m_transport) : std::nullopt; }

private:
    struct Attempt; // what one connection's events are checked against
    void open();
    void openSocket();
    void openRequest();
    io::HttpRequest request(bool stream) const;
    std::shared_ptr<Attempt> current(const std::weak_ptr<Attempt>& attempt) const; // null once it is over
    // Of a request: a part of the answer (false = no more of it), and its end.
    bool received(std::weak_ptr<Attempt> attempt, std::string_view chunk, bool stream);
    void answered(std::weak_ptr<Attempt> attempt, const base::Error* error, bool stream);
    void heard(const std::string& text);
    void ended(int status);
    void drop();
    void setUp(bool up);
    void openIn(Ms delay);
    Ms backoff();
    bool stepDown();
    std::string hello() const;

    double random(double from, double to) { return std::uniform_real_distribution<double>(from, to)(m_random); }

    io::Scheduler& m_scheduler;
    io::HttpClient& m_http;
    Options m_opt;
    Hooks m_hooks;
    io::Timer m_open;
    io::Timer m_silence;
    io::Timer m_better;
    io::Timer m_rewatch;
    Topics m_told;
    std::shared_ptr<Attempt> m_attempt; // null between connections
    std::unique_ptr<ws::Client> m_socket;
    std::shared_ptr<io::HttpCall> m_call;
    Transport m_transport = Transport::WebSocket;
    std::size_t m_step = 0;          // which of the transports
    std::vector<Transport> m_offers; // what the server says it can do; empty = not known
    Clock::time_point m_since{};
    // m_unknown: transports in a row answered with "no such thing"
    int m_failures = 0;
    int m_unknown = 0;
    bool m_on = false;
    bool m_up = false;
    bool m_greeted = false;
    bool m_replaced = false;
    std::mt19937 m_random
    {
        std::random_device{}()
    };
};

} // namespace updraft::live
