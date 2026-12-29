#include "updraft/fleet_client/FleetClient.h"

#include "updraft/fleet_client/SavedSession.h"

#include <algorithm>
#include <set>

namespace updraft::fleet_client
{

using base::Json;

const std::vector<FleetClient::List>& FleetClient::lists()
{
    static const std::vector<List> all =
    {
        {
            "machines",
            "/admin/machines",
            "machines",
            &FleetClient::m_machines,
            &Listener::machinesChanged
        },
        {
            "compliance",
            "/admin/compliance",
            nullptr,
            &FleetClient::m_compliance,
            &Listener::complianceChanged
        },
        {
            "fleet",
            "/admin/fleet",
            nullptr,
            &FleetClient::m_fleet,
            &Listener::fleetChanged
        },
        {
            "commands",
            "/admin/commands",
            nullptr,
            &FleetClient::m_commands,
            &Listener::commandsChanged
        },
    };

    return all;
}

FleetClient::FleetClient(io::Scheduler& scheduler, io::HttpClient& http)
    : m_scheduler(scheduler),
      m_http(http),
      m_calls(http),
      m_timer(scheduler)
{
    for (std::size_t i = 0; i < lists().size(); ++i)
    {
        m_paces.push_back(std::make_unique<Pace>(scheduler));

        auto callback = [this, i]
        {
            fetch(i);
        };

        m_paces[i]->soon.setCallback(std::move(callback));
    }

    m_timer.setRepeating(true);

    const auto onRefreshDue = [this]
    {
        refresh();
    };

    m_timer.setCallback(onRefreshDue);
}

FleetClient::~FleetClient() = default;

// What one server said is not true of another.
void FleetClient::forgetLists()
{
    m_machines = Json::Array();
    m_commands = m_compliance = m_fleet = Json::Object();
    m_updated.reset();
    m_connected = false;
    m_problem.clear();

    for (const List& list : lists())
    {
        if (m_listener.*list.changed)
        {
            (m_listener.*list.changed)();
        }
    }
}

std::string FleetClient::setServer(const std::string& base, const std::string& adminToken)
{
    if (std::string why = ApiCalls::checkServer(base); !why.empty())
    {
        return why;
    }

    if (adminToken.find_first_of("\r\n") != std::string::npos)
    {
        return "The admin token must be a single line.";
    }

    const bool another = !m_base.empty() && SavedSession::origin(m_base) != SavedSession::origin(base);

    m_base = base;
    m_token = adminToken;
    m_person = false;
    m_renewAt.reset();
    m_renewing = false;
    m_replacing = std::make_shared<Replacing>();
    m_held.clear(); // meant for whoever was here before

    if (another)
    {
        forgetLists();
    }

    if (m_line)
    {
        openLine(); // with the new sign-in
    }

    return {};
}

std::string FleetClient::setSession(const std::string& base, const Session& session)
{
    if (std::string why = setServer(base, session.token); !why.empty())
    {
        return why;
    }

    m_person = !session.shared;

    if (session.renewIn)
    {
        m_renewAt = Clock::now() + std::chrono::seconds(*session.renewIn * 8 / 10);
    }

    return {};
}

void FleetClient::startPolling(std::chrono::milliseconds every)
{
    m_every = every;
    m_timer.start(every);
    openLine();
    refresh();
}

void FleetClient::stopPolling()
{
    m_timer.stop();

    for (const auto& p : m_paces)
    {
        p->soon.stop();
    }

    const bool was = live();

    m_line.reset();

    if (was && m_listener.liveChanged)
    {
        m_listener.liveChanged(false);
    }
}

void FleetClient::openLine()
{
    if (!configured())
    {
        return;
    }

    live::Line::Options options;
    options.url = m_base;

    while (options.url.ends_with('/'))
    {
        options.url.pop_back();
    }

    options.url += "/admin/live";
    options.token = m_token;

    options.headers =
    {
        {
            "X-Updraft-Background",
            "1"
        }
    }; // an open console is not a person using it

    live::Line::Hooks hooks;

    hooks.news = [this](const live::Topics& t, live::Line::Ms)
    {
        heard(t);
    };

    hooks.changed = [this](bool up)
    {
        lineChanged(up);
    };

    hooks.refused = [this](int)
    {
        refresh();
    }; // an ordinary request says why, and what to do about it

    m_line = std::make_unique<live::Line>(m_scheduler, m_http, std::move(options), std::move(hooks));
    m_line->watch(topics());
    m_line->start();
}

void FleetClient::lineChanged(bool up)
{
    if (m_timer.isActive())
    {
        m_timer.start(up ? std::max(kSafetyNet, m_every) : m_every);
    }

    if (m_listener.liveChanged)
    {
        m_listener.liveChanged(up);
    }
}

std::vector<std::string> FleetClient::topics() const
{
    std::set<std::string> all;

    for (const List& l : lists())
    {
        all.insert(l.topic);
    }

    for (const auto& [id, w] : m_watches)
    {
        all.insert(w.topics.begin(), w.topics.end());
    }

    std::vector<std::string> some(all.begin(), all.end());

    if (some.size() > live::Hello::kMaxTopics)
    {
        some.resize(live::Hello::kMaxTopics); // the rest are asked for by timer
    }

    return some;
}

FleetClient::WatchId FleetClient::watch(std::vector<std::string> topics, std::function<void()> changed)
{
    const WatchId id = m_nextWatch++;

    m_watches[id] = { std::move(topics), std::move(changed) };

    if (m_line)
    {
        m_line->watch(this->topics());
    }

    return id;
}

void FleetClient::unwatch(WatchId id)
{
    if (m_watches.erase(id) > 0 && m_line)
    {
        m_line->watch(topics());
    }
}

void FleetClient::heard(const live::Topics& changed)
{
    for (std::size_t i = 0; i < lists().size(); ++i)
    {
        if (changed.contains(lists()[i].topic))
        {
            fetchSoon(i);
        }
    }

    std::vector<WatchId> whom;

    for (const auto& [id, w] : m_watches)
    {
        const auto matches = [&](const std::string& t)
        {
            return changed.contains(t);
        };

        if (std::ranges::any_of(w.topics, matches))
        {
            whom.push_back(id);
        }
    }

    for (const WatchId id : whom)
    {
        // one may end another's watch, or its own
        const auto it = m_watches.find(id);

        if (it == m_watches.end())
        {
            continue;
        }

        const auto otherChanged = it->second.changed;

        otherChanged();
    }
}

// A busy fleet changes all the time. What a list takes the server decides how often it is asked for: a twentieth of the
// time at most, and never less often than without a line.
void FleetClient::fetchSoon(std::size_t list)
{
    Pace& pace = *m_paces[list];

    if (pace.inFlight)
    {
        pace.again = true;
        return;
    }

    if (pace.soon.isActive())
    {
        return;
    }

    const auto apart =
        std::clamp<Clock::duration>(20 * pace.took, std::chrono::milliseconds(500), std::chrono::milliseconds(15000));
    const auto wait = pace.asked ? *pace.asked + apart - Clock::now() : Clock::duration::zero();

    if (wait <= Clock::duration::zero())
    {
        return fetch(list);
    }

    pace.soon.start(std::chrono::ceil<std::chrono::milliseconds>(wait));
}

bool FleetClient::settled() const
{
    const auto matches = [](const auto& p)
    {
        return p->inFlight || p->again || p->soon.isActive();
    };

    return std::ranges::none_of(m_paces, matches);
}

void FleetClient::refresh()
{
    if (!configured())
    {
        return;
    }

    for (std::size_t i = 0; i < lists().size(); ++i)
    {
        fetch(i);
    }
}

void FleetClient::request(const std::string& method, const std::string& path, const std::string& body, Callback done)
{
    ask(method, path, body, false, std::move(done));
}

// Straight on, or after the company sign-in was renewed. Nothing is ever sent twice.
void FleetClient::ask(const std::string& method, const std::string& path, const std::string& body, bool background,
                      Callback done)
{
    if (!configured())
    {
        if (done)
        {
            done(0, Json::Object());
        }

        return;
    }

    if (!m_renewing && !(m_renewAt && Clock::now() >= *m_renewAt))
    {
        return send(method, path, body, background, std::move(done));
    }

    auto sendHeld = [=, this]
    {
        send(method, path, body, background, done);
    };

    m_held.push_back(std::move(sendHeld));

    if (!m_renewing)
    {
        renew();
    }
}

void FleetClient::send(const std::string& method, const std::string& path, const std::string& body, bool background,
                       Callback done)
{
    const bool unattended = background && !(m_lastInput && Clock::now() - *m_lastInput < std::chrono::seconds(60));
    const bool replaces = replacesSession(path);

    m_replacing->open += replaces ? 1 : 0;

    auto onAnswer =
        [this, token = m_token, replaces, replacing = m_replacing, done = std::move(done)](int status, const Json& b)
    {
        if (token == m_token) // an answer to an older sign-in says nothing now
        {
            answered(status, b, replaces);
        }

        if (done)
        {
            done(status, b); // takes the new session over
        }

        replacing->open -= replaces ? 1 : 0;
    };

    m_calls.send({ method, m_base, path, body, m_token, unattended }, std::move(onAnswer));
}

bool FleetClient::replacesSession(const std::string& path)
{
    return path == "/admin/session/password" || path == "/admin/session/two-factor/remove";
}

void FleetClient::answered(int status, const Json& body, bool replaces)
{
    if (status == 401 && m_person)
    {
        if (!replaces && m_replacing->open > 0)
        {
            m_replacing->doubt = body;
            return;
        }

        return refused(body);
    }

    noteStatus(status);

    const auto doubt = replaces ? std::exchange(m_replacing->doubt, std::nullopt) : std::nullopt;
    if (doubt && status != 200) // there is no new session, so it was meant
    {
        refused(*doubt);
    }
}

void FleetClient::renew()
{
    m_renewing = true;

    const auto onRenewed = [this, token = m_token](int status, const Json& b)
    {
        if (token != m_token)
        {
            return;
        }

        renewed(status, b);
    };

    m_calls.send({ "POST", m_base, "/admin/session/renew", "{}", m_token }, onRenewed);
}

void FleetClient::renewed(int status, const Json& b)
{
    m_renewing = false;

    const auto left = b["renew_in"].integer();

    // no answer from the provider: try again soon; the session may still have some time left
    m_renewAt =
        Clock::now() + (status == 200 && left ? std::chrono::seconds(*left * 8 / 10) : std::chrono::seconds(20));

    if (status == 200 && !left)
    {
        m_renewAt.reset();
    }

    if (status == 401)
    {
        refused(b);
    }

    const auto held = std::move(m_held);

    m_held.clear();

    for (const auto& send : held)
    {
        send(); // after an ended session the server refuses them; the callers hear that
    }
}

// A 401 for a person: due for renewal, or over.
void FleetClient::refused(const Json& body)
{
    if (body["renew"].asBool())
    {
        if (!m_renewAt || Clock::now() < *m_renewAt - std::chrono::seconds(20))
        {
            m_renewAt = Clock::now();
        }

        return setConnected(false, "Waiting for your company's sign-in to confirm you again.");
    }

    stopPolling();

    const std::string why = body["message"].asString();
    const bool told = why.starts_with("Your "); // the server's own words about a company sign-in
    const std::string text = told ? why : "Your session has ended. Sign in again.";
    const bool first = m_connected || m_problem != text;

    setConnected(false, text);

    if (first && m_listener.sessionEnded)
    {
        m_listener.sessionEnded(text);
    }
}

void FleetClient::fetch(std::size_t list)
{
    Pace& pace = *m_paces[list];

    pace.soon.stop();
    pace.inFlight = true;
    pace.again = false;
    pace.asked = Clock::now();

    auto done = [this, list, token = m_token](int status, const Json& body)
    {
        fetched(list, token == m_token ? status : 0, body);
    };

    ask("GET", lists()[list].path, {}, true, std::move(done));
}

void FleetClient::fetched(std::size_t list, int status, const Json& body)
{
    Pace& pace = *m_paces[list];
    pace.inFlight = false;
    pace.took = Clock::now() - *pace.asked;

    if (std::exchange(pace.again, false))
    {
        fetchSoon(list);
    }

    if (status != 200)
    {
        return;
    }

    const List& otherList = lists()[list];

    this->*otherList.into = !otherList.key                  ? body
                            : body[otherList.key].isArray() ? body[otherList.key]
                                                            : Json::Array(); // a list, as Qt's toArray() read it

    if (m_listener.*otherList.changed)
    {
        (m_listener.*otherList.changed)();
    }
}

void FleetClient::noteStatus(int status)
{
    if (status == 0)
    {
        return setConnected(false, "Can't reach the fleet server.");
    }

    if (status == 401)
    {
        return setConnected(false, "The server refused the admin token.");
    }

    if (status >= 200 && status < 300)
    {
        m_updated = base::Time::now();
        return setConnected(true, {});
    }

    if (status >= 500)
    {
        return setConnected(false, "The fleet server had a problem (HTTP " + std::to_string(status) + ").");
    }
}

void FleetClient::setConnected(bool ok, const std::string& problem)
{
    if (ok == m_connected && problem == m_problem)
    {
        return;
    }

    m_connected = ok;
    m_problem = problem;

    if (m_listener.connectionChanged)
    {
        m_listener.connectionChanged(ok, problem);
    }
}

} // namespace updraft::fleet_client
