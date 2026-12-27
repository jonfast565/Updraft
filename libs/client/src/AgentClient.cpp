#include "updraft/client/AgentClient.h"
#include "updraft/base/Progress.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <map>
#include <cmath>

namespace updraft::client
{

using base::Json;

TrayState TrayText::stateFor(bool connected, const Json& st, const Json& products)
{
    if (!connected)
    {
        return TrayState::Offline;
    }

    if (!st["lastCheckError"].asString().empty() && st["state"].asString() == "idle")
    {
        return TrayState::Error;
    }

    if (st["paused"].asBool())
    {
        return TrayState::Paused;
    }

    if (st["state"].asString() == "working")
    {
        return TrayState::Working;
    }

    if (st["checking"].asBool())
    {
        return TrayState::Checking;
    }

    for (const Json& o : products.array())
    {
        const std::string& act = o["action"].asString();
        if (act == "upgrade" || act == "install" || act == "downgrade")
        {
            return TrayState::UpdateAvailable;
        }

        if (o.contains("pending"))
        {
            return TrayState::UpdateAvailable; // downloaded, waiting for approval
        }
    }

    return TrayState::Idle;
}

std::string TrayText::humanEta(double s)
{
    if (!(s >= 0) || std::isinf(s))
    {
        return "--";
    }

    const auto t = std::int64_t(std::ceil(s));

    if (t < 60)
    {
        return std::to_string(t) + " s";
    }

    if (t < 3600)
    {
        return std::to_string(t / 60) + " min " + std::to_string(t % 60) + " s";
    }

    return std::to_string(t / 3600) + " h " + std::to_string((t % 3600) / 60) + " min";
}

std::string TrayText::progressTimeText(const Json& p)
{
    if (!p.contains("elapsed"))
    {
        return {};
    }

    std::string t = base::ProgressText::duration(p["elapsed"].asNumber()) + " elapsed";

    const double left = p["remaining"].asNumber(-1);
    if (left >= 1)
    {
        t += " · about " + base::ProgressText::duration(left) + " left";
    }
    else if (left >= 0 && p["progress"].asNumber() >= 0.9)
    {
        t += " · almost done";
    }

    return t;
}

std::string TrayText::working(const Json& p)
{
    std::string t = "Updraft: " + p["kind"].asString() + " " + p["product"].asString() + " " + p["version"].asString() +
                    " (" + std::to_string(int(p["progress"].asNumber() * 100)) + "%)";

    if (p["of"].asInt() > 1)
    {
        t += " · " + std::to_string(p["number"].asInt()) + " of " + std::to_string(p["of"].asInt());
    }

    const bool download = p["phase"].asString() == "download";

    if (download && p.contains("rate"))
    {
        t += " · " + base::Text::bytesIec(p["rate"].asNumber()) + "/s";
    }

    const double left = p["remaining"].asNumber(-1);
    if (left >= 1)
    {
        t += " · about " + base::ProgressText::duration(left) + " left";
    }
    else if (download && p.contains("eta"))
    {
        t += " · download ETA " + humanEta(p["eta"].asNumber(-1));
    }

    return t;
}

std::string TrayText::tooltip(TrayState s, const Json& st, const Json& p)
{
    if (s == TrayState::Idle && st["nothingPublished"].asBool())
    {
        return "Updraft: nothing published yet";
    }

    switch (s)
    {
    case TrayState::Offline:
        return "Updraft: update agent not running";
    case TrayState::Idle:
        return "Updraft: up to date";
    case TrayState::Checking:
        return "Updraft: checking for updates…";
    case TrayState::Paused:
        return "Updraft: updates paused";
    case TrayState::UpdateAvailable:
        return "Updraft: updates available";
    case TrayState::Error:
        return "Updraft: " + st["lastCheckError"].asString();
    case TrayState::Working:
        return working(p);
    }

    return {};
}

AgentClient::AgentClient(io::Reactor& reactor, std::vector<std::string> candidates)
    : m_reactor(reactor),
      m_candidates(std::move(candidates)),
      m_retry(reactor)
{
    m_retry.setRepeating(true);
    m_retry.setCallback(
        [this]
        {
            tryConnect();
        });
}

AgentClient::~AgentClient() = default;

void AgentClient::start()
{
    m_retry.start(m_retryEvery);
    tryConnect();
}

Json AgentClient::pv(const std::string& product, const std::string& version)
{
    Json p = Json::Object();
    p.set("product", product);
    p.set("version", version);
    return p;
}

void AgentClient::cancel(std::int64_t job)
{
    Json p = Json::Object();
    send("cancel", p.set("job", Json(job)));
}

void AgentClient::controlWork(const std::string& op, std::int64_t job, const std::string& command)
{
    static const std::map<std::string, std::string> methods
    {
        {
            "stop",
            "stopWork"
        },
        {
            "pause",
            "pauseWork"
        },
        {
            "resume",
            "resumeWork"
        }
    };

    const auto it = methods.find(op);

    if (it == methods.end())
    {
        return;
    }

    Json p = Json::Object();

    if (command.empty())
    {
        p.set("job", Json(job));
    }
    else
    {
        p.set("command", command);
    }

    if (!m_connected || !m_ipc)
    {
        if (m_listener.workAnswered)
        {
            m_listener.workAnswered(op, "not connected to the update agent", false);
        }

        return;
    }

    m_ipc->call(it->second, p,
                [this, op, alive = std::weak_ptr<bool>(m_alive)](ipc::Reply r)
                {
                    if (alive.expired())
                    {
                        return;
                    }

                    if (m_listener.workAnswered)
                    {
                        m_listener.workAnswered(op, r.error, r.error.empty() && r.result["pending"].asBool());
                    }

                    if (!alive.expired())
                    {
                        loadWork();
                    }
                });
}

void AgentClient::setChannel(const std::string& product, const std::string& channel)
{
    Json p = Json::Object();
    p.set("product", product);
    send("setChannel", p.set("channel", channel));
}

void AgentClient::approve(const std::string& product, const std::string& version, const std::string& when)
{
    send("approve", pv(product, version).set("when", when));
}

void AgentClient::tryConnect()
{
    if (m_connected || m_candidates.empty())
    {
        return;
    }

    auto ipc = std::make_unique<ipc::AsyncClient>(m_reactor);

    const std::string& name = m_candidates[m_candidate++ % m_candidates.size()]; // the next try takes the other scope's
    if (!ipc->connect(name, nullptr))
    {
        return;
    }

    ipc->onEvent(
        [this](const std::string& n, const Json& p)
        {
            onEvent(n, p);
        });
    ipc->onClosed(
        [this]
        {
            m_reactor.post(
                [this, alive = std::weak_ptr<bool>(m_alive)]
                {
                    if (!alive.expired())
                    {
                        lost();
                    }
                });
        });
    m_ipc = std::move(ipc);
    connectedNow();
}

void AgentClient::connectedNow()
{
    m_connected = true;
    m_retry.stop();
    const std::weak_ptr<bool> alive = m_alive;

    if (m_listener.connectionChanged)
    {
        m_listener.connectionChanged(true);
    }

    if (alive.expired())
    {
        return;
    }

    refresh();
    loadHistory();
    loadJobs();
    loadWork();
    loadSchedules();
}

// The connection went (posted from AsyncClient's onClosed, so the channel is no longer in use).
void AgentClient::lost()
{
    m_ipc.reset();

    if (!m_connected)
    {
        return;
    }

    m_connected = false;
    m_status = Json::Object();
    m_progress = Json::Object();
    m_work = Json::Array();
    m_schedules = Json::Array();
    m_products = Json::Array(); // what it said is no longer known to be so
    m_jobs = Json::Array();
    m_history = Json::Array();
    m_retry.start(m_retryEvery);
    const std::weak_ptr<bool> alive = m_alive;

    if (m_listener.connectionChanged)
    {
        m_listener.connectionChanged(false);
    }

    for (const auto changed :
         {
             &Listener::statusChanged, &Listener::progressChanged, &Listener::workChanged, &Listener::productsChanged,
             &Listener::jobsChanged, &Listener::historyChanged, &Listener::schedulesChanged
         })
    {
        if (!alive.expired())
        {
            fire(m_listener.*changed);
        }
    }
}

void AgentClient::send(const std::string& method, const Json& params)
{
    if (!m_connected || !m_ipc)
    {
        if (m_listener.requestFailed)
        {
            m_listener.requestFailed(method, "not connected to the update agent");
        }

        return;
    }

    m_ipc->call(method, params,
                [this, method, alive = std::weak_ptr<bool>(m_alive)](ipc::Reply r)
                {
                    if (!alive.expired() && !r.error.empty() && m_listener.requestFailed)
                    {
                        m_listener.requestFailed(method, r.error);
                    }
                });
}

void AgentClient::fetch(const std::string& method, const Json& params, const char* key, Json AgentClient::* into,
                        std::function<void()> Listener::* changed)
{
    if (!m_connected || !m_ipc)
    {
        return;
    }

    m_ipc->call(method, params,
                [=, this, alive = std::weak_ptr<bool>(m_alive)](ipc::Reply r)
                {
                    if (alive.expired() || !r.error.empty())
                    {
                        return;
                    }

                    this->*into = key ? r.result[key] : r.result;
                    fire(m_listener.*changed);
                });
}

void AgentClient::refresh()
{
    fetch("status", Json::Object(), nullptr, &AgentClient::m_status, &Listener::statusChanged);
    fetch("computer", Json::Object(), nullptr, &AgentClient::m_computer, &Listener::computerChanged);
    fetch("listProducts", Json::Object(), "products", &AgentClient::m_products, &Listener::productsChanged);
}

void AgentClient::loadHistory(int limit)
{
    if (limit > 0)
    {
        m_historyLimit = limit;
    }

    Json p = Json::Object();
    fetch("history", p.set("limit", m_historyLimit), "events", &AgentClient::m_history, &Listener::historyChanged);
}

void AgentClient::loadJobs(int limit)
{
    if (limit > 0)
    {
        m_jobsLimit = limit;
    }

    Json p = Json::Object();
    fetch("jobs", p.set("limit", m_jobsLimit), "jobs", &AgentClient::m_jobs, &Listener::jobsChanged);
}

void AgentClient::loadWork()
{
    fetch("work", Json::Object(), "work", &AgentClient::m_work, &Listener::workChanged);
}

void AgentClient::loadSchedules()
{
    fetch("schedules", Json::Object(), "schedules", &AgentClient::m_schedules, &Listener::schedulesChanged);
}

Json AgentClient::progressNow() const
{
    Json p = m_progress;

    if (p.size() == 0 || !m_progressAt)
    {
        return p;
    }

    const double age = std::chrono::duration<double>(Clock::now() - *m_progressAt).count();

    if (p.contains("elapsed"))
    {
        p.set("elapsed", p["elapsed"].asNumber() + age);
    }

    if (p["remaining"].asNumber(-1) >= 0)
    {
        p.set("remaining", std::max(0.0, p["remaining"].asNumber() - age));
    }

    return p;
}

void AgentClient::onEvent(const std::string& name, const Json& p)
{
    // Each handler may end in a listener that destroys the client: the follow-up calls check first.
    const std::weak_ptr<bool> alive = m_alive;
    const auto then = [&](auto&& f)
    {
        if (!alive.expired())
        {
            f();
        }
    };

    if (name == "jobProgress")
    {
        const bool newJob = m_progress["job"].integer().value_or(-1) != p["job"].integer().value_or(-2);
        const bool newPhase = newJob || m_progress["phase"].asString() != p["phase"].asString();
        m_progress = p;
        m_progressAt = Clock::now();
        fire(m_listener.progressChanged);

        if (newJob)
        {
            then(
                [&]
                {
                    loadJobs();
                }); // the running job appears in the list
        }

        if (newPhase)
        {
            then(
                [&]
                {
                    loadWork();
                }); // what may be paused or stopped depends on the phase
        }
    }
    else if (name == "jobFinished")
    {
        m_progress = Json::Object();
        fire(m_listener.progressChanged);
        then(
            [&]
            {
                if (m_listener.jobFinished)
                {
                    m_listener.jobFinished(p);
                }
            });
        then(
            [&]
            {
                refresh();
                loadHistory();
                loadJobs();
                loadWork();
            });
    }
    else if (name == "stateChanged")
    {
        m_status = p;
        fire(m_listener.statusChanged);
        then(
            [&]
            {
                fetch("listProducts", Json::Object(), "products", &AgentClient::m_products, &Listener::productsChanged);
            });
    }
    else if (name == "updateReady" || name == "approvalNeeded")
    {
        const auto& f = name == "updateReady" ? m_listener.updateReady : m_listener.approvalNeeded;
        if (f)
        {
            f(p);
        }

        then(
            [&]
            {
                refresh();
            });
    }
    else if (name == "log")
    {
        loadHistory();
        then(
            [&]
            {
                loadWork();
            }); // scripts and fetches from the fleet say what they do in the log
    }
    else if (name == "sessionNotice")
    {
        if (m_listener.sessionNotice)
        {
            m_listener.sessionNotice(p["kind"].asString(), p["text"].asString());
        }
    }
    else if (name == "workChanged")
    { // paused, held or going again
        loadWork();
    }
    else if (name == "schedulesChanged")
    {
        loadSchedules();
    }
    else if (name == "policyUpdated" || name == "checkStarted")
    {
        refresh();
    }
}

} // namespace updraft::client
