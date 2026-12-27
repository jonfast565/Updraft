#include "updraft/desk_helper/DeskHelper.h"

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
    client::DeskClient::Listener l;
    l.status = [this]
    {
        return status();
    };

    l.offer = [this](const Json& o)
    {
        onOffer(o);
    };

    l.end = [this]
    {
        if (m_session)
        {
            m_session->end("ended-here");
        }
    };

    l.refused = [this](const std::string&)
    {
        later(
            [this]
            {
                leave();
            });
    };

    l.lost = [this]
    {
        later(
            [this]
            {
                leave();
            });
    }; // without the agent nobody keeps the limits or the history

    m_client.setListener(std::move(l));
    m_client.setPass(m_opt.pass);
    m_client.setEvery(m_opt.every);

    if (m_opt.serverLookup)
    {
        m_client.setServerLookup(m_opt.serverLookup);
    }

    // The agent that started this says where it listens, and may have a name of its own (`ipc_name`): it counts who answers there.
    m_client.setSystemCheck(m_opt.systemCheck ? m_opt.systemCheck : [](const std::string &, const ipc::Peer &server) { return server.known && server.admin; });
    m_wait.setCallback(
        [this]
        {
            if (!m_offer)
            {
                leave();
            }
        });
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
    const desk::Permissions p = m_desktop->permissions();
    Json s;

    if (m_offer)
    {
        s.set("id", m_offer->command.id);
    }

    return s.set("state", desk::SessionStates::name(m_desktop->sessionState()))
        .set("view", p.view)
        .set("control", p.control);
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
    auto o = m_client.servedBySystem() ? client::DeskOffer::read(offer, true, base::Time::now(), &why) : std::nullopt;

    if (!o || o->ask || o->macro())
    {
        m_client.answer(offer["id"].asString(), false, "denied",
                        [this](const Json&, const std::string&)
                        {
                            later(
                                [this]
                                {
                                    leave();
                                });
                        });
        return;
    }

    m_offer = std::move(o);
    m_client.answer(m_offer->command.id, true, {},
                    [this](const Json&, const std::string& error)
                    {
                        if (error.empty())
                        {
                            runSession();
                        }
                        else
                        {
                            later(
                                [this]
                                {
                                    leave();
                                });
                        }
                    });
}

void DeskHelper::runSession()
{
    desk::HostSession::Options o = OfferedSession::options(*m_offer);
    o.unattended = true;
#ifdef _WIN32
    o.attention = [this]
    {
        later(
            [this]
            {
                m_client.pressAttention();
            });
    }; // only a service may
#endif

    desk::HostSession::Events e;
    e.live = [this]
    {
        later(
            [this]
            {
                m_client.started(m_offer->command.id);
            });
    };

    e.ended = [this](const desk::HostSession::Summary& s)
    {
        later(
            [this, s]
            {
                ended(s);
            });
    };

    m_session = std::make_unique<desk::HostSession>(*m_desktop, o, std::move(e));
    m_client.sign(m_offer->command.id, m_session->publicKey(), m_session->code(),
                  [this](const Json& r, const std::string& error)
                  {
                      if (!error.empty())
                      {
                          return later(
                              [this]
                              {
                                  ended({ "failed", 0, 0, 0, 0, 0 });
                              });
                      }

                      OfferedSession::start(m_session.get(), m_offer->command.desktop, r);
                  });
}

void DeskHelper::ended(const desk::HostSession::Summary& s)
{
    if (m_left)
    {
        return;
    }

    m_client.ended(m_offer->command.id,
                   OfferedSession::summary(s).set("state", desk::SessionStates::name(m_desktop->sessionState())),
                   [this](const Json&, const std::string&)
                   {
                       later(
                           [this]
                           {
                               leave();
                           });
                   });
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
    m_reactor.post(
        [f = std::move(f), alive = std::weak_ptr<bool>(m_alive)]
        {
            if (!alive.expired())
            {
                f();
            }
        });
}

} // namespace updraft::desk_helper
