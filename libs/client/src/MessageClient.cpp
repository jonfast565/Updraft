#include "updraft/client/MessageClient.h"

#include "updraft/base/Text.h"
#include "updraft/ipc/Client.h"

namespace updraft::client
{

using base::Json;

MessageClient::MessageClient(io::Reactor& reactor, const std::string& agentName)
    : m_name(ipc::Client::messagesName(agentName)),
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

void MessageClient::start()
{
    m_timer.start(m_every);
    tick();
}

void MessageClient::tick()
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
            if (name == "messagesChanged")
            {
                got(p["messages"]);
            }
        };

        ipc->onEvent(onEvent);

        auto onClosed = [this, alive]
        {
            auto path = [this, alive]
            {
                if (!alive.expired())
                {
                    m_ipc.reset();
                }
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
            got(r.result["messages"]);
        }
    };

    m_ipc->call("messages", Json(Json::Object{}), std::move(body));
}

void MessageClient::shown(const std::string& id)
{
    if (m_ipc)
    {
        const auto body = [](const ipc::Reply&) {};

        m_ipc->call("messageShown", Json().set("id", id), body);
    }
}

} // namespace updraft::client
