// +--------------------------------------------------------------------------------------------------+
// | File:        AgentClient.h                                                                       |
// | Description: A reconnecting view of one agent over IPC, on a reactor (the GUI's, under Qt).      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/client/Export.h"
#include "updraft/client/TrayState.h"
#include "updraft/client/TrayText.h"
#include "updraft/io/Reactor.h"
#include "updraft/io/Timer.h"
#include "updraft/ipc/AsyncClient.h"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace updraft::client
{

// A reconnecting view of one agent over IPC, on a reactor (the GUI's, under Qt). It keeps the latest status, products,
// progress, jobs and history so a late-created view can render at once, and tells its Listener what changed. Every
// callback runs on the reactor's thread.
class UPDRAFT_CLIENT_EXPORT AgentClient
{
public:
    struct Listener
    {
        std::function<void(bool connected)> connectionChanged;
        std::function<void()> statusChanged;
        std::function<void()> productsChanged;
        std::function<void()> computerChanged;
        std::function<void()> progressChanged;
        std::function<void()> historyChanged;
        std::function<void()> jobsChanged;
        std::function<void()> workChanged;
        std::function<void()> schedulesChanged;
        // The agent's answer to stop/pause/resume: `error` is its refusal (empty when taken); `pending` when it
        // happens at the work's next safe point rather than at once.
        std::function<void(const std::string& op, const std::string& error, bool pending)> workAnswered;
        std::function<void(const base::Json& result)> jobFinished; // {product, version, ok, state, error, kind}
        std::function<void(const base::Json& release)>
            updateReady; // downloaded and verified; installs at release.installAt
        std::function<void(const std::string& kind, const std::string& text)>
            // a terminal, or services and logs (manage), was opened here from the fleet console, or ended
            sessionNotice;
        std::function<void(const base::Json& release)>
            approvalNeeded; // {product, version, notes, notify, forceAt, ...}
        std::function<void(const std::string& method, const std::string& error)> requestFailed;
        std::function<std::shared_ptr<void>()> asked; // what it returns is let go once the agent answered
    };

    // `candidates`: socket names tried in turn (system agent first, then user agent).
    AgentClient(io::Reactor& reactor, std::vector<std::string> candidates);
    ~AgentClient();
    AgentClient(const AgentClient&) = delete;
    AgentClient& operator=(const AgentClient&) = delete;

    void setListener(Listener l) { m_listener = std::move(l); }

    void start(); // connect, and keep trying every retry interval while not connected

    void setRetry(std::chrono::milliseconds every) { m_retryEvery = every; }

    bool connected() const { return m_connected; }

    const base::Json& status() const { return m_status; }

    const base::Json& products() const { return m_products; }

    const base::Json& computer() const { return m_computer; } // ComputerDetails

    const base::Json& progress() const { return m_progress; } // the last jobProgress while a job runs, else {}

    // The same, with elapsed/remaining moved on by the time since it arrived (for a once-a-second refresh).
    base::Json progressNow() const;

    const base::Json& jobs() const { return m_jobs; } // recent jobs with timing, newest first

    const base::Json& history() const { return m_history; }

    // Work under way, waiting or paused: [{command, job?, kind, state, phase?, can: [stop|pause|resume]}].
    const base::Json& work() const { return m_work; }

    const base::Json& schedules() const { return m_schedules; } // scripts that run by themselves: [{id, name, next?}]

    TrayState trayState() const { return TrayText::stateFor(m_connected, m_status, m_products); }

    void refresh();

    void checkNow() { send("checkNow"); }

    void install(const std::string& product, const std::string& version) { send("install", pv(product, version)); }

    void rollback(const std::string& product, const std::string& version = {})
    {
        send("rollback", pv(product, version));
    }

    void cancel(std::int64_t job);
    // Stop, pause or resume one piece of work: an install job, or what a signed command started (by its id).
    void controlWork(const std::string& op, std::int64_t job, const std::string& command = {});

    void setPaused(bool p) { send(p ? "pause" : "resume"); }

    void setChannel(const std::string& product, const std::string& channel);

    void launchInstaller(const std::string& product, const std::string& version)
    {
        send("launchInstaller", pv(product, version));
    }

    // a release waiting for approval (install_mode ask): when = "now" | "window" (the next maintenance window) | a time
    void approve(const std::string& product, const std::string& version, const std::string& when = "now");

    void skip(const std::string& product, const std::string& version) { send("skip", pv(product, version)); }

    // A limit is kept, so what an event loads again is as long as what is shown.
    void loadHistory(int limit = 0);
    void loadJobs(int limit = 0);

    int historyLimit() const { return m_historyLimit; }

    int jobsLimit() const { return m_jobsLimit; }

    void loadWork();
    void loadSchedules();

private:
    using Clock = std::chrono::steady_clock;
    static base::Json pv(const std::string& product, const std::string& version);
    void tryConnect();
    void connectedNow();
    void lost();
    void send(const std::string& method, const base::Json& params = base::Json::Object());
    // Calls `method` and, when it succeeds, stores `key` of the result (or all of it) in `into` and runs `changed`.
    void fetch(const std::string& method, const base::Json& params, const char* key, base::Json AgentClient::* into,
               std::function<void()> AgentClient::Listener::* changed);
    void onEvent(const std::string& name, const base::Json& event);
    void onJobProgress(const base::Json& event);
    void onJobFinished(const base::Json& event);
    void onStateChanged(const base::Json& event);
    void onRelease(const std::function<void(const base::Json&)>& tell, const base::Json& event);
    void onLog();
    void onSessionNotice(const base::Json& event);

    static void fire(const std::function<void()>& f)
    {
        if (f)
        {
            f();
        }
    }

    io::Reactor& m_reactor;
    std::vector<std::string> m_candidates;
    std::size_t m_candidate = 0;
    std::unique_ptr<ipc::AsyncClient> m_ipc;
    io::Timer m_retry;
    std::chrono::milliseconds m_retryEvery{ 3000 };
    bool m_connected = false;
    base::Json m_status = base::Json::Object();
    base::Json m_progress = base::Json::Object();
    base::Json m_computer = base::Json::Object();
    base::Json m_products = base::Json::Array();
    base::Json m_history = base::Json::Array();
    base::Json m_jobs = base::Json::Array();
    base::Json m_work = base::Json::Array();
    base::Json m_schedules = base::Json::Array();
    int m_historyLimit = 200;
    int m_jobsLimit = 50;
    std::optional<Clock::time_point> m_progressAt;
    Listener m_listener;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true); // a listener may destroy the client
};

} // namespace updraft::client
