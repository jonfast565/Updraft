#include "updraft/client/MessageClient.h"

#include "updraft/base/Text.h"
#include "updraft/ipc/Client.h"

namespace updraft::client
{

using base::Json;

std::vector<ReceivedMessage> ReceivedMessage::read(const Json& list)
{
    std::vector<ReceivedMessage> out;

    for (const Json& o : list.array())
    {
        ReceivedMessage m
        {
            o["id"].asString(),
            base::Text::trimmed(o["by"].asString()),
            {},
            base::Time::parseIso(o["sent"].asString()).value_or(base::TimePoint{})
        };

        std::string why;
        const Json said =
            Json().set("title", o["title"]).set("text", o["text"]).set("urgent", o["urgent"].asBool(false));
        if (!m.id.empty() && fleet::UserMessage::read(said, &m.message, &why))
        {
            out.push_back(std::move(m));
        }
    }

    return out;
}

MessageClient::MessageClient(io::Reactor& reactor, const std::string& agentName)
    : m_name(ipc::Client::messagesName(agentName)),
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

        ipc->onEvent(
            [this](const std::string& name, const Json& p)
            {
                if (name == "messagesChanged")
                {
                    got(p["messages"]);
                }
            });
        ipc->onClosed(
            [this, alive]
            {
                m_reactor.post(
                    [this, alive]
                    {
                        if (!alive.expired())
                        {
                            m_ipc.reset();
                        }
                    });
            });
        m_ipc = std::move(ipc);
    }

    m_ipc->call("messages", Json(Json::Object{}),
                [this, alive](const ipc::Reply& r)
                {
                    if (!alive.expired() && r.error.empty())
                    {
                        got(r.result["messages"]);
                    }
                });
}

void MessageClient::shown(const std::string& id)
{
    if (m_ipc)
    {
        m_ipc->call("messageShown", Json().set("id", id), [](const ipc::Reply&) {});
    }
}

} // namespace updraft::client
