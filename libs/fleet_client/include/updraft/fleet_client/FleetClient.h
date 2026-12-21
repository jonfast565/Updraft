#pragma once
#include "updraft/fleet_client/Export.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/io/Http.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>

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
    };

    FleetClient(io::Scheduler &scheduler, io::HttpClient &http);
    ~FleetClient();
    FleetClient(const FleetClient &) = delete;
    FleetClient &operator=(const FleetClient &) = delete;

    void setListener(Listener l) { m_listener = std::move(l); }
    // https, or http to localhost (tests, local servers). Returns an empty string when accepted, else why not.
    std::string setServer(const std::string &base, const std::string &adminToken);
    bool configured() const { return !m_base.empty() && !m_token.empty(); }
    const std::string &server() const { return m_base; }

    void startPolling(std::chrono::milliseconds every = std::chrono::milliseconds(15000));
    void stopPolling() { m_timer.stop(); }
    void refresh();
    // `path` is absolute ("/admin/rules"); the answer's body is {} unless it is a JSON object.
    void request(const std::string &method, const std::string &path, const std::string &body, Callback done);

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
    void noteStatus(int status, bool networkError);
    void setConnected(bool ok, const std::string &problem);
    static base::Json objectOf(const std::string &body);

    io::HttpClient &m_http;
    io::Timer m_timer;
    std::string m_base, m_token;
    base::Json m_machines = base::Json::Array();
    base::Json m_commands = base::Json().set("commands", base::Json::Array());
    base::Json m_compliance = base::Json::Object(), m_fleet = base::Json::Object();
    std::optional<base::TimePoint> m_updated;
    bool m_connected = false;
    std::string m_problem;
    Listener m_listener;
    std::set<std::shared_ptr<io::HttpCall>> m_calls;   // in flight; aborted with the client
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::fleet_client
