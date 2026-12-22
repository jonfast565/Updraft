#pragma once
#include "updraft/agent/Export.h"
#include "updraft/base/Json.h"
#include "updraft/io/Http.h"
#include "updraft/io/Timer.h"

#include <chrono>
#include <functional>
#include <memory>
#include <random>
#include <string>

namespace updraft::agent {

// With report.live: one request the fleet server keeps open (POST /v1/wait) and answers when a command waits for this
// machine. The answer carries no command. It only makes the agent report now, and that report's answer is checked like
// any other, so a hostile server gains nothing but the time of a report.
class UPDRAFT_AGENT_EXPORT WakeLine {
public:
    using Clock = std::chrono::steady_clock;
    struct Settings {
        std::string url, token, userAgent;
        std::chrono::milliseconds hold = std::chrono::seconds(280);      // quiet for this long: ask anew
        std::chrono::milliseconds retry = std::chrono::seconds(5);       // after a failure, doubled up to longestRetry
        std::chrono::milliseconds longestRetry = std::chrono::minutes(15);
        std::chrono::milliseconds healthy = std::chrono::seconds(20);    // kept open this long, then cut (a proxy): no failure
    };
    struct Hooks {
        std::function<base::Json::Object()> fields;   // as in a report: the machine, its groups, the commands it has seen
        std::function<bool()> allowed;                // false on a metered connection
        std::function<void()> wake;                   // report now; reported() must follow
    };
    // Where to wait, from report.url; "" when that does not end in /v1/report.
    static std::string urlFor(const std::string &reportUrl);

    WakeLine(io::Scheduler &scheduler, std::unique_ptr<io::HttpClient> http, Settings settings, Hooks hooks);
    void start() { ask(); }
    void reported(bool taken);                        // a report is over; `taken`: the server accepted it

private:
    void ask();
    void answered(int status, const std::string &body);
    void askIn(std::chrono::milliseconds delay);
    void failed();
    std::string seen() const { return base::Json(m_hooks.fields()).dump(); }
    double random(double from, double to) { return std::uniform_real_distribution<double>(from, to)(m_random); }

    std::unique_ptr<io::HttpClient> m_http;
    Settings m_settings;
    Hooks m_hooks;
    io::Timer m_timer;
    std::shared_ptr<io::HttpCall> m_call;
    Clock::time_point m_asked{};
    std::string m_seen;                               // what was said when asking
    bool m_waking = false;                            // told of a command; its report is not over yet
    int m_failures = 0;
    std::mt19937 m_random{std::random_device{}()};
};

} // namespace updraft::agent
