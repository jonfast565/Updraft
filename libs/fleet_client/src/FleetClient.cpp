#include "updraft/fleet_client/FleetClient.h"
#include "updraft/base/Url.h"

namespace updraft::fleet_client {

using base::Json;

FleetClient::FleetClient(io::Scheduler &scheduler, io::HttpClient &http) : m_http(http), m_timer(scheduler)
{
    m_timer.setRepeating(true);
    m_timer.setCallback([this] { refresh(); });
}

FleetClient::~FleetClient()
{
    for (const auto &c : m_calls) c->abort();
}

std::string FleetClient::setServer(const std::string &base, const std::string &adminToken)
{
    const auto u = base::Url::parse(base);
    const bool local = u && u->scheme() == "http" && (u->host() == "127.0.0.1" || u->host() == "localhost");
    if (!u || !u->hasAuthority() || u->host().empty() || !(u->scheme() == "https" || local))
        return "The server address must be an https URL.";
    if (!u->userInfo().empty()) return "The server address must not contain a user name or password.";
    if (adminToken.find_first_of("\r\n") != std::string::npos) return "The admin token must be a single line.";
    m_base = base;
    m_token = adminToken;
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
    fetch("/admin/commands", "commands", &FleetClient::m_commands, &Listener::commandsChanged);
}

Json FleetClient::objectOf(const std::string &body)
{
    auto j = Json::parse(body);
    return j && j->isObject() ? std::move(*j) : Json::Object();
}

void FleetClient::request(const std::string &method, const std::string &path, const std::string &body, Callback done)
{
    const auto base = base::Url::parse(m_base);
    const auto url = base ? base::Url::resolve(*base, path) : std::nullopt;
    if (!configured() || !url) {
        if (done) done(0, Json::Object());
        return;
    }
    io::HttpRequest r;
    r.method = method;
    r.url = url->toString();
    r.body = body;
    r.timeoutMs = 15000;
    r.setHeader("Content-Type", "application/json");
    r.setHeader("Authorization", "Bearer " + m_token);   // backends never follow a redirect: the token goes here only
    struct State {
        int status = 0;
        std::string body;
        std::weak_ptr<io::HttpCall> call;   // m_calls owns it: the call's handlers hold this state, so no cycle
        bool done = false;
    };
    auto st = std::make_shared<State>();
    io::HttpClient::Handlers h;
    h.onResponse = [st](const io::HttpResponse &resp) { st->status = resp.status; return true; };
    h.onData = [st](std::string_view chunk) { st->body.append(chunk); return true; };
    h.onDone = [this, st, done = std::move(done), alive = std::weak_ptr<bool>(m_alive)](const base::Error *error) {
        if (alive.expired()) return;
        st->done = true;
        m_calls.erase(st->call.lock());
        noteStatus(st->status, error != nullptr && st->status == 0);
        if (!alive.expired() && done) done(st->status, objectOf(st->body));
    };
    auto call = m_http.send(std::move(r), std::move(h));
    st->call = call;
    if (call && !st->done) m_calls.insert(std::move(call));   // a backend may have finished it already
}

void FleetClient::fetch(const std::string &path, const char *key, Json FleetClient::*into, std::function<void()> Listener::*changed)
{
    request("GET", path, {}, [this, key, into, changed](int status, const Json &body) {
        if (status != 200) return;
        this->*into = !key ? body : body[key].isArray() ? body[key] : Json::Array();   // a list, as Qt's toArray() read it
        if (m_listener.*changed) (m_listener.*changed)();
    });
}

void FleetClient::noteStatus(int status, bool networkError)
{
    if (networkError) return setConnected(false, "Can't reach the fleet server.");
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
