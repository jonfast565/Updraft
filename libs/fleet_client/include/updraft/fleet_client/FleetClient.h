#pragma once
#include "updraft/fleet_client/Export.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet_client/ApiCalls.h"
#include "updraft/fleet_client/Session.h"
#include "updraft/io/Http.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace updraft::fleet_client {

// A client of updraft-fleet-server's admin API. It polls the four lists the console shows, keeps the latest of each,
// and says whether the server could be reached. Writes (rules, commands) go through request(). Every callback runs on
// the scheduler's thread.
class UPDRAFT_FLEET_CLIENT_EXPORT FleetClient {
public:
    using Callback = std::function<void(int status, const base::Json &body)>;   // status 0: no answer
    struct Listener {
        std::function<void()> machinesChanged, complianceChanged, fleetChanged, commandsChanged;
        std::function<void(bool connected, const std::string &problem)> connectionChanged;
        // The server no longer takes the session. Polling has stopped, the lists stay, nothing is sent again.
        std::function<void(const std::string &why)> sessionEnded;
    };

    FleetClient(io::Scheduler &scheduler, io::HttpClient &http);
    ~FleetClient();
    FleetClient(const FleetClient &) = delete;
    FleetClient &operator=(const FleetClient &) = delete;

    void setListener(Listener l) { m_listener = std::move(l); }
    // https, or http to localhost (tests, local servers). Returns an empty string when accepted, else why not.
    std::string setServer(const std::string &base, const std::string &adminToken);
    // The same with someone signed in; a company sign-in is renewed in time on the way to the next request.
    std::string setSession(const std::string &base, const Session &session);
    const std::string &token() const { return m_token; }
    bool configured() const { return !m_base.empty() && !m_token.empty(); }
    const std::string &server() const { return m_base; }

    void startPolling(std::chrono::milliseconds every = std::chrono::milliseconds(15000));
    void stopPolling() { m_timer.stop(); }
    void refresh();
    // `path` is absolute ("/admin/rules"); the answer's body is {} unless it is a JSON object.
    void request(const std::string &method, const std::string &path, const std::string &body, Callback done);
    // A GET that a timer makes, not a person: it does not keep an unattended session alive, unless someone has just used the
    // program (noteActivity).
    void poll(const std::string &path, Callback done) { ask("GET", path, {}, true, std::move(done)); }
    void noteActivity() { m_lastInput = Clock::now(); }

    const base::Json &machines() const { return m_machines; }       // GET /admin/machines
    const base::Json &compliance() const { return m_compliance; }   // GET /admin/compliance
    const base::Json &fleet() const { return m_fleet; }             // GET /admin/fleet (versions, failures, rollouts)
    const base::Json &commands() const { return m_commands["commands"]; }   // GET /admin/commands
    const base::Json &commandsAnswer() const { return m_commands; }          // ...with what else it says ("kept_days")
    bool connected() const { return m_connected; }
    const std::string &problem() const { return m_problem; }        // why not connected ("" when connected or never tried)
    std::optional<base::TimePoint> updated() const { return m_updated; }

private:
    void fetch(const std::string &path, const char *key, base::Json FleetClient::*into, std::function<void()> Listener::*changed);
    void ask(const std::string &method, const std::string &path, const std::string &body, bool background, Callback done);
    void send(const std::string &method, const std::string &path, const std::string &body, bool background, Callback done);
    void renew();
    void refused(const base::Json &body);
    void noteStatus(int status);
    void setConnected(bool ok, const std::string &problem);

    using Clock = std::chrono::steady_clock;
    ApiCalls m_calls;
    io::Timer m_timer;
    std::string m_base, m_token;
    bool m_person = false;                       // m_token is a session, not the shared token
    std::optional<Clock::time_point> m_renewAt;  // ask the server to renew before the next request from then on
    bool m_renewing = false;
    std::optional<Clock::time_point> m_lastInput;
    std::vector<std::function<void()>> m_held;   // requests waiting for that
    base::Json m_machines = base::Json::Array();
    base::Json m_commands = base::Json().set("commands", base::Json::Array());
    base::Json m_compliance = base::Json::Object(), m_fleet = base::Json::Object();
    std::optional<base::TimePoint> m_updated;
    bool m_connected = false;
    std::string m_problem;
    Listener m_listener;
};

} // namespace updraft::fleet_client
