#include "updraft/client/RestartClient.h"

#include "updraft/base/Text.h"
#include "updraft/ipc/Client.h"

namespace updraft::client
{

using base::Json;

std::optional<RestartPlan> RestartPlan::read(const Json& o)
{
    const auto at = base::Time::parseIso(o["at"].asString()), latest = base::Time::parseIso(o["latest"].asString());

    if (!o.isObject() || !at || !latest)
    {
        return std::nullopt;
    }

    RestartPlan p;
    p.command = o["command"].asString();
    p.by = base::Text::trimmed(o["by"].asString());
    p.at = *at;
    p.latest = *latest;
    const std::string& phase = o["phase"].asString();
    p.phase = phase == "warning" ? Phase::Warning : phase == "restarting" ? Phase::Restarting : Phase::Planned;
    p.postpone = o["postpone"].asBool(false);
    return p;
}

RestartClient::RestartClient(io::Reactor& reactor, const std::string& agentName)
    : m_name(ipc::Client::restartName(agentName)),
      m_reactor(reactor),
      m_timer(reactor)
{
    m_timer.setRepeating(true);
    m_timer.setCallback(
        [this]
        {
            tick();
        });
}

void RestartClient::start()
{
    m_timer.start(m_every);
    tick();
}

void RestartClient::tick()
{
    const std::weak_ptr<bool> alive = m_alive;

    if (!m_ipc)
    {
        auto ipc = std::make_unique<ipc::AsyncClient>(m_reactor);

        if (!ipc->connect(m_name, nullptr))
        {
            return; // nothing there, or someone who may not be (ipc::ServerCheck)
        }

        ipc->onEvent(
            [this](const std::string& name, const Json& p)
            {
                if (name == "restartChanged")
                {
                    got(p["restart"]);
                }
            });
        ipc->onClosed(
            [this, alive]
            {
                m_reactor.post(
                    [this, alive]
                    {
                        if (alive.expired())
                        {
                            return;
                        }

                        m_ipc.reset();
                        got({});
                    });
            });
        m_ipc = std::move(ipc);
    }

    m_ipc->call("restartStatus", Json(Json::Object{}),
                [this, alive](const ipc::Reply& r)
                {
                    if (!alive.expired() && r.error.empty())
                    {
                        got(r.result["restart"]);
                    }
                });
}

void RestartClient::got(const Json& restart)
{
    if (m_changed)
    {
        m_changed(RestartPlan::read(restart));
    }
}

void RestartClient::postpone(int minutes, std::function<void(const std::string& error)> done)
{
    if (!m_ipc)
    {
        return done("not connected to the update agent");
    }

    m_ipc->call("postponeRestart", Json().set("minutes", minutes),
                [this, alive = std::weak_ptr<bool>(m_alive), done = std::move(done)](const ipc::Reply& r)
                {
                    if (alive.expired())
                    {
                        return;
                    }

                    done(r.error);

                    if (!alive.expired() && r.error.empty())
                    {
                        got(r.result["restart"]);
                    }
                });
}

} // namespace updraft::client
