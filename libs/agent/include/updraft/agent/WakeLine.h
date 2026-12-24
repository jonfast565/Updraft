#pragma once
#include "updraft/agent/Export.h"
#include "updraft/base/Json.h"
#include "updraft/io/Http.h"
#include "updraft/io/Timer.h"
#include "updraft/live/Line.h"

#include <chrono>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace updraft::agent {

// With report.live: a line to the fleet server (live::Line) on which it says that a command waits for this machine. It
// carries no command. It only makes the agent report now, and that report's answer is checked like any other, so a
// hostile server gains nothing but the time of a report, and that less and less often.
class UPDRAFT_AGENT_EXPORT WakeLine {
public:
    using Clock = std::chrono::steady_clock;
    struct Settings {
        std::string url, userAgent;
        std::function<std::string(const std::string &method, const std::string &url, const std::string &body)> authorization;   // signs each request
        std::vector<live::Transport> transports = live::Transports::all();
        std::chrono::milliseconds retry = std::chrono::seconds(5);       // after a failure, doubled up to longestRetry
        std::chrono::milliseconds longestRetry = std::chrono::minutes(15);
    };
    struct Hooks {
        std::function<base::Json::Object()> fields;   // as in a report: the machine, its groups, the commands it has seen
        std::function<bool()> allowed;                // false on a metered connection
        std::function<void()> wake;                   // report now; reported() must follow
    };
    // Where the line goes, from report.url; "" when that does not end in /v1/report.
    static std::string urlFor(const std::string &reportUrl);

    WakeLine(io::Scheduler &scheduler, std::unique_ptr<io::HttpClient> http, Settings settings, Hooks hooks);
    void start() { m_line.start(); }
    void reported(bool taken);                        // a report is over; `taken`: the server accepted it

private:
    void told(std::chrono::milliseconds after);
    void wakeIn(std::chrono::milliseconds delay);
    void wakeLater();                                 // later each time
    std::string seen() const { return base::Json(m_hooks.fields()).dump(); }

    std::unique_ptr<io::HttpClient> m_http;
    Settings m_settings;
    Hooks m_hooks;
    io::Timer m_timer;
    std::string m_before;                             // what the agent had seen when it began to report
    Clock::time_point m_notBefore{};
    bool m_waking = false, m_again = false;           // a report for a wake is under way; another one came meanwhile
    int m_failures = 0;
    std::mt19937 m_random{std::random_device{}()};
    live::Line m_line;                                // last: it uses the rest
};

} // namespace updraft::agent
