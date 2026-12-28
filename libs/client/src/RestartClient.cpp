#include "updraft/client/RestartClient.h"

#include "updraft/base/Text.h"
#include "updraft/client/RestartPlan.h"
#include "updraft/ipc/Client.h"

namespace updraft::client
{

using base::Json;

RestartClient::RestartClient(io::Reactor& reactor, const std::string& agentName)
    : m_name(ipc::Client::restartName(agentName)),
      m_reactor(reactor),
      m_timer(reactor)
{
    m_timer.setRepeating(true);

    const auto callback = [this]
    {
        tick();
    };

    m_timer.setCallback(callback);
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

        const auto onEvent = [this](const std::string& name, const Json& p)
        {
            if (name == "restartChanged")
            {
                got(p["restart"]);
            }
        };

        ipc->onEvent(onEvent);

        auto onClosed = [this, alive]
        {
            auto path = [this, alive]
            {
                if (alive.expired())
                {
                    return;
                }

                m_ipc.reset();
                got({});
            };

            m_reactor.post(std::move(path));
        };

        ipc->onClosed(std::move(onClosed));
        m_ipc = std::move(ipc);
    }

    auto body = [this, alive](const ipc::Reply& r)
    {
        if (!alive.expired() && r.error.empty())
        {
            got(r.result["restart"]);
        }
    };

    m_ipc->call("restartStatus", Json(Json::Object{}), std::move(body));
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

    auto body = [this, alive = std::weak_ptr<bool>(m_alive), done = std::move(done)](const ipc::Reply& r)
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
    };

    m_ipc->call("postponeRestart", Json().set("minutes", minutes), std::move(body));
}

} // namespace updraft::client
