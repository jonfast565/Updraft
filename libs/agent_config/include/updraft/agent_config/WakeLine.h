// +--------------------------------------------------------------------------------------------------+
// | File:        WakeLine.h                                                                          |
// | Description: With report.live: a line to the fleet server (live::Line) on which it says that     |
// |              something waits for this machine: a command, settings, or another policy.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"
#include "updraft/base/Json.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/Timer.h"
#include "updraft/live/Line.h"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace updraft::agent
{

// With report.live: a line to the fleet server (live::Line) on which it says that something waits for this machine: a
// command, settings, or another policy. It carries none of it. It only makes the agent report or check now, and what
// comes of that is checked like any other time, so a hostile server gains nothing but the time of a report or check,
// and that less and less often.
class UPDRAFT_AGENT_CONFIG_EXPORT WakeLine
{
public:
    using Clock = std::chrono::steady_clock;

    struct Settings
    {
        std::string url;
        std::string userAgent;
        std::function<std::string(const std::string& method, const std::string& url, const std::string& body)>
            authorization; // signs each request
        std::vector<live::Transport> transports = live::Transports::all();
        std::chrono::milliseconds retry = std::chrono::seconds(5); // after a failure, doubled up to longestRetry
        std::chrono::milliseconds longestRetry = std::chrono::minutes(15);
    };

    struct Hooks
    {
        std::function<base::Json::Object()> fields; // as in a report: the machine, its groups, the commands it has seen
        std::function<bool()> allowed;              // false on a metered connection
        // Report now, or, with a time, check for updates unless a check began since then; reported() must follow.
        std::function<void(std::optional<Clock::time_point> check)> wake;
        std::function<void(bool there)> heard; // the server answered on the line, or nobody did; may be empty
    };

    // Where the line goes, from report.url; "" when that does not end in /v1/report.
    static std::string urlFor(const std::string& reportUrl);

    WakeLine(io::Scheduler& scheduler, std::unique_ptr<io::HttpClient> http, Settings settings, Hooks hooks);

    void start() { m_line.start(); }

    void again(); // at once: the network is another one, or the server is somewhere else

    void reported(bool taken); // a report is over; `taken`: the server accepted it

private:
    void told(const live::Topics& topics, std::chrono::milliseconds after);
    void heard(bool there) const;
    void wakeIn(std::chrono::milliseconds delay);
    void wakeLater(); // later each time

    std::string seen() const { return base::Json(m_hooks.fields()).dump(); }

    std::unique_ptr<io::HttpClient> m_http;
    Settings m_settings;
    Hooks m_hooks;
    io::Timer m_timer;
    std::string m_before; // what the agent had seen when it began to report
    Clock::time_point m_notBefore{};
    std::optional<Clock::time_point> m_updates; // when it was last told of updates, until that was seen to
    // a report for a wake is under way; another one came meanwhile
    bool m_waking = false;
    bool m_again = false;
    int m_failures = 0;
    std::mt19937 m_random
    {
        std::random_device{}()
    };
    live::Line m_line; // last: it uses the rest
};

} // namespace updraft::agent
