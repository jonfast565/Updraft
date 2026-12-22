#include "updraft/fleet_client/FleetClient.h"

namespace updraft::fleet_client {

using base::Json;

FleetClient::FleetClient(io::Scheduler &scheduler, io::HttpClient &http) : m_calls(http), m_timer(scheduler)
{
    m_timer.setRepeating(true);
    m_timer.setCallback([this] { refresh(); });
}

FleetClient::~FleetClient() = default;

std::string FleetClient::setServer(const std::string &base, const std::string &adminToken)
{
    if (std::string why = ApiCalls::checkServer(base); !why.empty()) return why;
    if (adminToken.find_first_of("\r\n") != std::string::npos) return "The admin token must be a single line.";
    m_base = base;
    m_token = adminToken;
    m_person = false;
    m_renewAt.reset();
    m_renewing = false;
    m_held.clear();   // meant for whoever was here before
    return {};
}

std::string FleetClient::setSession(const std::string &base, const Session &session)
{
    if (std::string why = setServer(base, session.token); !why.empty()) return why;
    m_person = !session.shared;
    if (session.renewIn) m_renewAt = Clock::now() + std::chrono::seconds(*session.renewIn * 8 / 10);
    return {};
}

void FleetClient::startPolling(std::chrono::milliseconds every)
{
    m_timer.start(every);
    refresh();
}

void FleetClient::refresh()
{
    if (!configured()) return;
    fetch("/admin/machines", "machines", &FleetClient::m_machines, &Listener::machinesChanged);
    fetch("/admin/compliance", nullptr, &FleetClient::m_compliance, &Listener::complianceChanged);
    fetch("/admin/fleet", nullptr, &FleetClient::m_fleet, &Listener::fleetChanged);
    fetch("/admin/commands", nullptr, &FleetClient::m_commands, &Listener::commandsChanged);
}

void FleetClient::request(const std::string &method, const std::string &path, const std::string &body, Callback done)
{
    ask(method, path, body, false, std::move(done));
}

// Straight on, or after the company sign-in was renewed. Nothing is ever sent twice.
void FleetClient::ask(const std::string &method, const std::string &path, const std::string &body, bool background, Callback done)
{
    if (!configured()) {
        if (done) done(0, Json::Object());
        return;
    }
    if (!m_renewing && !(m_renewAt && Clock::now() >= *m_renewAt)) return send(method, path, body, background, std::move(done));
    m_held.push_back([=, this] { send(method, path, body, background, done); });
    if (!m_renewing) renew();
}

void FleetClient::send(const std::string &method, const std::string &path, const std::string &body, bool background, Callback done)
{
    const bool unattended = background && !(m_lastInput && Clock::now() - *m_lastInput < std::chrono::seconds(60));
    m_calls.send({method, m_base, path, body, m_token, unattended}, [this, token = m_token, done = std::move(done)](int status, const Json &b) {
        if (token == m_token) status == 401 && m_person ? refused(b) : noteStatus(status);   // an answer to an older sign-in says nothing now
        if (done) done(status, b);
    });
}

void FleetClient::renew()
{
    m_renewing = true;
    m_calls.send({"POST", m_base, "/admin/session/renew", "{}", m_token}, [this, token = m_token](int status, const Json &b) {
        if (token != m_token) return;
        m_renewing = false;
        const auto left = b["renew_in"].integer();
        // no answer from the provider: try again soon; the session may still have some time left
        m_renewAt = Clock::now() + (status == 200 && left ? std::chrono::seconds(*left * 8 / 10) : std::chrono::seconds(20));
        if (status == 200 && !left) m_renewAt.reset();
        if (status == 401) refused(b);
        const auto held = std::move(m_held);
        m_held.clear();
        for (const auto &send : held) send();   // after an ended session the server refuses them; the callers hear that
    });
}

// A 401 for a person: due for renewal, or over.
void FleetClient::refused(const Json &body)
{
    if (body["renew"].asBool()) {
        if (!m_renewAt || Clock::now() < *m_renewAt - std::chrono::seconds(20)) m_renewAt = Clock::now();
        return setConnected(false, "Waiting for your company's sign-in to confirm you again.");
    }
    m_timer.stop();
    const std::string why = body["message"].asString();
    const bool told = why.starts_with("Your ");   // the server's own words about a company sign-in
    const std::string text = told ? why : "Your session has ended. Sign in again.";
    const bool first = m_connected || m_problem != text;
    setConnected(false, text);
    if (first && m_listener.sessionEnded) m_listener.sessionEnded(text);
}

void FleetClient::fetch(const std::string &path, const char *key, Json FleetClient::*into, std::function<void()> Listener::*changed)
{
    ask("GET", path, {}, true, [this, key, into, changed, token = m_token](int status, const Json &body) {
        if (status != 200 || token != m_token) return;
        this->*into = !key ? body : body[key].isArray() ? body[key] : Json::Array();   // a list, as Qt's toArray() read it
        if (m_listener.*changed) (m_listener.*changed)();
    });
}

void FleetClient::noteStatus(int status)
{
    if (status == 0) return setConnected(false, "Can't reach the fleet server.");
    if (status == 401) return setConnected(false, "The server refused the admin token.");
    if (status >= 200 && status < 300) {
        m_updated = base::Time::now();
        return setConnected(true, {});
    }
    if (status >= 500) return setConnected(false, "The fleet server had a problem (HTTP " + std::to_string(status) + ").");
}

void FleetClient::setConnected(bool ok, const std::string &problem)
{
    if (ok == m_connected && problem == m_problem) return;
    m_connected = ok;
    m_problem = problem;
    if (m_listener.connectionChanged) m_listener.connectionChanged(ok, problem);
}

} // namespace updraft::fleet_client
