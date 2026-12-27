#include "updraft/client/SettingsClient.h"

#include "updraft/ipc/Client.h"

namespace updraft::client
{

using base::Json;

SettingsClient::SettingsClient(io::Reactor& reactor, const std::string& agentName)
    : m_name(ipc::Client::settingsName(agentName)),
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

void SettingsClient::start()
{
    m_timer.start(m_every);
    tick();
}

void SettingsClient::tick()
{
    if (m_ipc)
    {
        return;
    }

    auto ipc = std::make_unique<ipc::AsyncClient>(m_reactor);

    if (!ipc->connect(m_name, nullptr))
    {
        return; // nothing there, or someone who may not be (ipc::ServerCheck)
    }

    ipc->onEvent(
        [this](const std::string& name, const Json&)
        {
            if (name == "settingsChanged")
            {
                refresh();
            }
        });
    ipc->onClosed(
        [this, alive = std::weak_ptr<bool>(m_alive)]
        {
            m_reactor.post(
                [this, alive]
                {
                    if (!alive.expired())
                    {
                        lost();
                    }
                });
        });
    m_ipc = std::move(ipc);
    refresh();
}

// What it said last stays: whoever is changing something doesn't lose it while the agent starts again.
void SettingsClient::lost()
{
    m_ipc.reset();
    tell();
}

void SettingsClient::refresh()
{
    if (!m_ipc)
    {
        return tick();
    }

    m_ipc->call("settings", Json(Json::Object{}),
                [this, alive = std::weak_ptr<bool>(m_alive)](const ipc::Reply& r)
                {
                    if (alive.expired())
                    {
                        return;
                    }

                    m_problem = r.error;

                    if (r.error.empty())
                    {
                        m_view = r.result;
                    }

                    tell();
                });
}

void SettingsClient::check(const Json& edit, Then then)
{
    if (!m_ipc)
    {
        return then(ipc::Reply::fail("the agent is not running"));
    }

    m_ipc->call("settingsCheck", Json().set("edit", edit), std::move(then));
}

} // namespace updraft::client
