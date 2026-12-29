#include "updraft/client/AgentClient.h"

#include "updraft/base/Text.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace updraft::client
{

using base::Json;

AgentClient::AgentClient(io::Reactor& reactor, std::vector<std::string> candidates)
    : m_reactor(reactor),
      m_candidates(std::move(candidates)),
      m_retry(reactor)
{
    m_retry.setRepeating(true);

    const auto callback = [this]
    {
        tryConnect();
    };

    m_retry.setCallback(callback);
}

AgentClient::~AgentClient() = default;

void AgentClient::start()
{
    m_retry.start(m_retryEvery);
    tryConnect();
}

Json AgentClient::pv(const std::string& product, const std::string& version)
{
    Json object = Json::Object();

    object.set("product", product);
    object.set("version", version);
    return object;
}

void AgentClient::cancel(std::int64_t job)
{
    Json object = Json::Object();

    send("cancel", object.set("job", Json(job)));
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

    Json object = Json::Object();

    if (command.empty())
    {
        object.set("job", Json(job));
    }
    else
    {
        object.set("command", command);
    }

    if (!m_connected || !m_ipc)
    {
        if (m_listener.workAnswered)
        {
            m_listener.workAnswered(op, "not connected to the update agent", false);
        }

        return;
    }

    auto body = [this, op, alive = std::weak_ptr<bool>(m_alive)](ipc::Reply r)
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
    };

    m_ipc->call(it->second, object, std::move(body));
}

void AgentClient::setChannel(const std::string& product, const std::string& channel)
{
    Json object = Json::Object();

    object.set("product", product);
    send("setChannel", object.set("channel", channel));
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

    const auto onAgentEvent = [this](const std::string& n, const Json& p)
    {
        onEvent(n, p);
    };

    ipc->onEvent(onAgentEvent);

    const auto onClosed = [this]
    {
        auto path = [this, alive = std::weak_ptr<bool>(m_alive)]
        {
            if (!alive.expired())
            {
                lost();
            }
        };

        m_reactor.post(std::move(path));
    };

    ipc->onClosed(onClosed);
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

    auto mark = m_listener.asked ? m_listener.asked() : nullptr;

    auto body = [this, method, alive = std::weak_ptr<bool>(m_alive), mark = std::move(mark)](ipc::Reply r)
    {
        if (!alive.expired() && !r.error.empty() && m_listener.requestFailed)
        {
            m_listener.requestFailed(method, r.error);
        }
    };

    m_ipc->call(method, params, std::move(body));
}

void AgentClient::fetch(const std::string& method, const Json& params, const char* key, Json AgentClient::* into,
                        std::function<void()> Listener::* changed)
{
    if (!m_connected || !m_ipc)
    {
        return;
    }

    auto body = [=, this, alive = std::weak_ptr<bool>(m_alive)](ipc::Reply r)
    {
        if (alive.expired() || !r.error.empty())
        {
            return;
        }

        this->*into = key ? r.result[key] : r.result;
        fire(m_listener.*changed);
    };

    m_ipc->call(method, params, std::move(body));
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

    Json object = Json::Object();

    fetch("history", object.set("limit", m_historyLimit), "events", &AgentClient::m_history, &Listener::historyChanged);
}

void AgentClient::loadJobs(int limit)
{
    if (limit > 0)
    {
        m_jobsLimit = limit;
    }

    Json object = Json::Object();

    fetch("jobs", object.set("limit", m_jobsLimit), "jobs", &AgentClient::m_jobs, &Listener::jobsChanged);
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
    Json progress = m_progress;

    if (progress.size() == 0 || !m_progressAt)
    {
        return progress;
    }

    const double age = std::chrono::duration<double>(Clock::now() - *m_progressAt).count();

    if (progress.contains("elapsed"))
    {
        progress.set("elapsed", progress["elapsed"].asNumber() + age);
    }

    if (progress["remaining"].asNumber(-1) >= 0)
    {
        progress.set("remaining", std::max(0.0, progress["remaining"].asNumber() - age));
    }

    return progress;
}

// A listener may destroy the client, so whatever follows one checks `alive` first.
void AgentClient::onJobProgress(const Json& event)
{
    const std::weak_ptr<bool> alive = m_alive;
    const bool newJob = m_progress["job"].integer().value_or(-1) != event["job"].integer().value_or(-2);
    const bool newPhase = newJob || m_progress["phase"].asString() != event["phase"].asString();

    m_progress = event;
    m_progressAt = Clock::now();
    fire(m_listener.progressChanged);

    if (newJob && !alive.expired())
    {
        loadJobs(); // the running job appears in the list
    }

    if (newPhase && !alive.expired())
    {
        loadWork(); // what may be paused or stopped depends on the phase
    }
}

void AgentClient::onJobFinished(const Json& event)
{
    const std::weak_ptr<bool> alive = m_alive;

    m_progress = Json::Object();
    fire(m_listener.progressChanged);

    if (!alive.expired() && m_listener.jobFinished)
    {
        m_listener.jobFinished(event);
    }

    if (alive.expired())
    {
        return;
    }

    refresh();
    loadHistory();
    loadJobs();
    loadWork();
}

void AgentClient::onStateChanged(const Json& event)
{
    const std::weak_ptr<bool> alive = m_alive;

    m_status = event;
    fire(m_listener.statusChanged);

    if (!alive.expired())
    {
        fetch("listProducts", Json::Object(), "products", &AgentClient::m_products, &Listener::productsChanged);
    }
}

void AgentClient::onRelease(const std::function<void(const Json&)>& tell, const Json& event)
{
    const std::weak_ptr<bool> alive = m_alive;

    if (tell)
    {
        tell(event);
    }

    if (!alive.expired())
    {
        refresh();
    }
}

void AgentClient::onLog()
{
    const std::weak_ptr<bool> alive = m_alive;

    loadHistory();

    if (!alive.expired())
    {
        loadWork(); // scripts and fetches from the fleet say what they do in the log
    }
}

void AgentClient::onSessionNotice(const Json& event)
{
    if (m_listener.sessionNotice)
    {
        m_listener.sessionNotice(event["kind"].asString(), event["text"].asString());
    }
}

void AgentClient::onEvent(const std::string& name, const Json& event)
{
    if (name == "jobProgress")
    {
        onJobProgress(event);
    }
    else if (name == "jobFinished")
    {
        onJobFinished(event);
    }
    else if (name == "stateChanged")
    {
        onStateChanged(event);
    }
    else if (name == "updateReady")
    {
        onRelease(m_listener.updateReady, event);
    }
    else if (name == "approvalNeeded")
    {
        onRelease(m_listener.approvalNeeded, event);
    }
    else if (name == "log")
    {
        onLog();
    }
    else if (name == "sessionNotice")
    {
        onSessionNotice(event);
    }
    else if (name == "workChanged")
    {
        // paused, held or going again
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
