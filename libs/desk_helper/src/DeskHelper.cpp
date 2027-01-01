#include "updraft/desk_helper/DeskHelper.h"

#include "updraft/desk/Backends.h"
#include "updraft/desk/SessionStates.h"
#include "updraft/desk_helper/OfferedSession.h"

namespace updraft::desk_helper
{

using base::Json;

DeskHelper::DeskHelper(io::Reactor& reactor, Options options, std::function<void()> over)
    : m_reactor(reactor),
      m_opt(std::move(options)),
      m_over(std::move(over)),
      m_desktop(m_opt.desktop ? m_opt.desktop() : desk::Backends::unattended()),
      m_client(reactor, m_opt.agent),
      m_wait(reactor)
{
    client::DeskClient::Listener listener;

    listener.status = [this]
    {
        return status();
    };

    listener.offer = [this](const Json& o)
    {
        onOffer(o);
    };

    listener.end = [this]
    {
        if (m_session)
        {
            m_session->end("ended-here");
        }
    };

    listener.refused = [this](const std::string&)
    {
        const auto turn = [this]
        {
            leave();
        };

        later(turn);
    };

    listener.lost = [this]
    {
        const auto turn = [this]
        {
            leave();
        };

        later(turn);
    }; // without the agent nobody keeps the limits or the history

    m_client.setListener(std::move(listener));
    m_client.setPass(m_opt.pass);
    m_client.setEvery(m_opt.every);

    if (m_opt.serverLookup)
    {
        m_client.setServerLookup(m_opt.serverLookup);
    }

    // The agent that started this says where it listens, and may have a name of its own (`ipc_name`): it counts who
    // answers there.
    const auto systemCheck = [](const std::string&, const ipc::Peer& server)
    {
        return server.known && server.admin;
    };

    m_client.setSystemCheck(m_opt.systemCheck ? m_opt.systemCheck : systemCheck);

    const auto callback = [this]
    {
        if (!m_offer)
        {
            leave();
        }
    };

    m_wait.setCallback(callback);
}

DeskHelper::~DeskHelper()
{
    m_alive.reset();
}

void DeskHelper::start()
{
    m_wait.start(m_opt.offerWithin);
    m_client.start();
}

void DeskHelper::stop()
{
    if (m_session)
    {
        m_session->end("ended-here");
    }
    else
    {
        leave();
    }
}

Json DeskHelper::status() const
{
    const desk::Permissions permissions = m_desktop->permissions();
    Json json;

    if (m_offer)
    {
        json.set("id", m_offer->command.id);
    }

    return json.set("state", desk::SessionStates::name(m_desktop->sessionState()))
        .set("view", permissions.view)
        .set("control", permissions.control);
}

void DeskHelper::onOffer(const Json& offer)
{
    if (m_left)
    {
        return;
    }

    if (m_offer)
    {
        if (offer["id"].asString() != m_offer->command.id)
        {
            leave(); // the agent dropped it
        }

        return;
    }

    if (offer.isObject() && offer["stage"].asString() == "offered")
    {
        begin(offer);
    }
}

// Only the system may say that nobody need be asked, so an agent that isn't it gets nothing from here.
void DeskHelper::begin(const Json& offer)
{
    std::string why;
    auto content =
        m_client.servedBySystem() ? client::DeskOffer::read(offer, true, base::Time::now(), &why) : std::nullopt;

    if (!content || content->ask || content->macro())
    {
        const auto cancelled = [this](const Json&, const std::string&)
        {
            const auto turn = [this]
            {
                leave();
            };

            later(turn);
        };

        m_client.answer(offer["id"].asString(), false, "denied", cancelled);
        return;
    }

    m_offer = std::move(content);

    const auto onAnswered = [this](const Json&, const std::string& error)
    {
        if (error.empty())
        {
            runSession();
        }
        else
        {
            const auto turn = [this]
            {
                leave();
            };

            later(turn);
        }
    };

    m_client.answer(m_offer->command.id, true, {}, onAnswered);
}

void DeskHelper::runSession()
{
    desk::HostSession::Options options = OfferedSession::options(*m_offer);
    options.unattended = true;
    options.whyNotMicrophone = "unattended"; // nobody is there to be asked, whatever the agent says

#ifdef _WIN32
    options.attention = [this]
    {
        const auto turn = [this]
        {
            m_client.pressAttention();
        };

        later(turn);
    }; // only a service may
#endif

    desk::HostSession::Events e;

    e.live = [this]
    {
        const auto turn = [this]
        {
            m_client.started(m_offer->command.id);
        };

        later(turn);
    };

    e.controlled = [this](bool on)
    {
        const auto turn = [this, on]
        {
            m_doing.controls = on;
            m_client.now(m_offer->command.id, m_doing);
        };

        later(turn);
    };

    e.sounds = [this](desk::SoundLine line, bool on)
    {
        const auto turn = [this, line, on]
        {
            OfferedSession::note(&m_doing, line, on);
            m_client.now(m_offer->command.id, m_doing);
        };

        later(turn);
    };

    e.ended = [this](const desk::HostSession::Summary& s)
    {
        auto turn = [this, s]
        {
            ended(s);
        };

        later(std::move(turn));
    };

    m_session = std::make_unique<desk::HostSession>(*m_desktop, options, std::move(e));

    const auto done = [this](const Json& r, const std::string& error)
    {
        if (!error.empty())
        {
            const auto turn = [this]
            {
                ended({ "failed" });
            };

            return later(turn);
        }

        OfferedSession::start(m_session.get(), m_offer->command.desktop, r);
    };

    m_client.sign(m_offer->command.id, m_session->publicKey(), m_session->code(), done);
}

void DeskHelper::ended(const desk::HostSession::Summary& s)
{
    if (m_left)
    {
        return;
    }

    const auto done = [this](const Json&, const std::string&)
    {
        const auto turn = [this]
        {
            leave();
        };

        later(turn);
    };

    m_client.ended(m_offer->command.id,
                   OfferedSession::summary(s).set("state", desk::SessionStates::name(m_desktop->sessionState())), done);
}

void DeskHelper::leave()
{
    if (std::exchange(m_left, true))
    {
        return;
    }

    m_session.reset(); // lets go of the keyboard and mouse before it is gone
    m_over();
}

void DeskHelper::later(std::function<void()> f)
{
    auto path = [f = std::move(f), alive = std::weak_ptr<bool>(m_alive)]
    {
        if (!alive.expired())
        {
            f();
        }
    };

    m_reactor.post(std::move(path));
}

} // namespace updraft::desk_helper
