#include "updraft/client/DeskClient.h"

#include "updraft/base/Crypto.h"
#include "updraft/ipc/Client.h"

namespace updraft::client
{

using base::Json;

DeskClient::DeskClient(io::Reactor& reactor, const std::string& agentName)
    : m_reactor(reactor),
      m_name(ipc::Client::deskName(agentName)),
      m_timer(reactor)
{
    m_timer.setRepeating(true);

    const auto callback = [this]
    {
        tick();
    };

    m_timer.setCallback(callback);
}

DeskClient::~DeskClient() = default;

void DeskClient::start()
{
    m_timer.start(m_every);
    tick();
}

void DeskClient::tick()
{
    if (m_ipc)
    {
        return hello();
    }

    auto ipc = std::make_unique<ipc::AsyncClient>(m_reactor);

    if (m_serverOf)
    {
        ipc->setServerLookup(m_serverOf);
    }

    if (!ipc->connect(m_name, nullptr))
    {
        return; // nothing there, or someone who may not be (ipc::ServerCheck)
    }

    const auto onEvent = [this](const std::string& name, const Json&)
    {
        if (name == "deskChanged")
        {
            hello();
        }
    };

    ipc->onEvent(onEvent);

    const auto onClosed = [this]
    {
        auto path = [this, alive = std::weak_ptr<bool>(m_alive)]
        {
            if (alive.expired())
            {
                return;
            }

            m_ipc.reset();

            if (m_listener.lost)
            {
                m_listener.lost();
            }
        };

        m_reactor.post(std::move(path));
    };

    ipc->onClosed(onClosed);
    m_ipc = std::move(ipc);
    hello();
}

void DeskClient::hello()
{
    const auto done = [this](const Json& r, const std::string& error)
    {
        if (!error.empty())
        {
            if (m_listener.refused)
            {
                m_listener.refused(error);
            }

            return;
        }

        const std::weak_ptr<bool> alive = m_alive;

        for (const Json& n : r["notices"].array())
        {
            if (m_listener.notice)
            {
                m_listener.notice(n.asString());
            }
        }

        if (!alive.expired() && m_listener.offer)
        {
            m_listener.offer(r["offer"]);
        }

        if (!alive.expired() && m_listener.sharing)
        {
            m_listener.sharing(r["sharing"]);
        }

        if (!alive.expired() && m_listener.end && r["end"].asBool(false))
        {
            m_listener.end();
        }
    };

    call("deskHello", m_listener.status ? m_listener.status() : Json(Json::Object{}), done);
}

void DeskClient::call(const std::string& method, Json params, Done done)
{
    if (!m_ipc)
    {
        if (done)
        {
            done(Json(Json::Object{}), "not connected to the update agent");
        }

        return;
    }

    if (!m_pass.empty())
    {
        params.set("helper", m_pass);
    }

    auto onAnswer = [done = std::move(done), alive = std::weak_ptr<bool>(m_alive)](const ipc::Reply& r)
    {
        if (!alive.expired() && done)
        {
            done(r.result, r.error);
        }
    };

    m_ipc->call(method, params, std::move(onAnswer));
}

void DeskClient::answer(const std::string& id, bool allow, const std::string& why, Done done)
{
    Json json;

    call("deskAnswer", json.set("id", id).set("allow", allow).set("why", why), std::move(done));
}

void DeskClient::allowSeeing(const std::string& id, Done done)
{
    Json json;

    call("deskAnswer", json.set("id", id).set("allow", true).set("control", false), std::move(done));
}

void DeskClient::now(const std::string& id, const Doing& doing)
{
    Json json;

    call("deskNow",
         json.set("id", id)
             .set("controls", doing.controls)
             .set("hears", doing.hears)
             .set("listens", doing.listens)
             .set("speaks", doing.speaks),
         {});
}

void DeskClient::sign(const std::string& id, const std::string& hostKey, const std::string& code, Done done)
{
    Json json;

    call("deskSign", json.set("id", id).set("key", base::Crypto::toBase64(hostKey)).set("code", code), std::move(done));
}

void DeskClient::started(const std::string& id)
{
    Json json;

    call("deskStarted", json.set("id", id), {});
}

void DeskClient::ended(const std::string& id, Json summary, Done done)
{
    call("deskEnded", summary.set("id", id), std::move(done));
}

} // namespace updraft::client
