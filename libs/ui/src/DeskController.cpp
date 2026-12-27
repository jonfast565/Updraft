#include "updraft/ui/DeskController.h"

#include "updraft/base/AppPaths.h"
#include "updraft/desk_helper/OfferedSession.h"

#include <QCoreApplication>
#include <QMetaObject>

namespace updraft::ui
{

using base::Json;

DeskController::DeskController(const QStringList& agents, notify::Notifier* notifier, QObject* parent)
    : DeskController(agents, notifier, Options{}, parent)
{}

DeskController::DeskController(const QStringList& agents, notify::Notifier* notifier, Options options, QObject* parent)
    : QObject(parent),
      m_notifier(notifier),
      m_opt(std::move(options))
{
    if (!m_opt.desktop)
    {
        m_opt.desktop = []
        {
            return desk::Backends::make(base::AppPaths::stateDir(base::AppPaths::Scope::User));
        };
    }

    for (const QString& name : agents)
    {
        auto c = std::make_unique<client::DeskClient>(m_reactor, name.toStdString());
        client::DeskClient* from = c.get();
        client::DeskClient::Listener l;
        l.status = [this]
        {
            return status();
        };

        l.offer = [this, from](const Json& o)
        {
            onOffer(from, o);
        };

        l.notice = [this](const std::string& t)
        {
            notice(t);
        };

        l.sharing = [this, from](const Json& s)
        {
            onSharing(from, s);
        };

        l.lost = [this, from]
        {
            onLost(from);
        };

        c->setListener(std::move(l));
        c->setEvery(std::chrono::milliseconds(m_opt.helloMs));

        if (m_opt.serverLookup)
        {
            c->setServerLookup(m_opt.serverLookup);
        }

        if (m_opt.systemCheck)
        {
            c->setSystemCheck(m_opt.systemCheck);
        }

        m_clients.push_back(std::move(c));
    }
}

DeskController::~DeskController()
{
    ++m_turn;

    if (m_consent)
    {
        delete m_consent.data();
    }

    reset();
}

void DeskController::start()
{
    for (const auto& c : m_clients)
    {
        c->start();
    }
}

// The backend is made in the background, as a Wayland portal may take its time to answer. One that cannot do everything is
// made again now and then: what was missing may have been installed or started since.
void DeskController::lookAtDesktop()
{
    if (m_making.valid())
    {
        if (m_making.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
        {
            return;
        }

        auto made = m_making.get();
        if (!m_offer)
        {
            m_desktop = std::move(made);
        }

        return;
    }

    const auto now = desk::Clock::now();

    if (m_desktop && (m_offer || now < m_lookedAt + std::chrono::milliseconds(m_opt.lookAgainMs)))
    {
        return;
    }

    const auto lacks = [](const std::string& why)
    {
        return why.starts_with("unsupported");
    };

    if (m_desktop)
    {
        if (const desk::Permissions p = m_desktop->permissions(); !lacks(p.view) && !lacks(p.control))
        {
            return;
        }
    }

    m_lookedAt = now;
    m_making = std::async(std::launch::async,
                          [this, make = m_opt.desktop]
                          {
                              auto made = make();
                              QMetaObject::invokeMethod(this, &DeskController::tellDesktop, Qt::QueuedConnection);
                              return made;
                          });
}

// The agent hears of a new desktop at once: until then it refuses, because it can't know whether the screen is locked.
void DeskController::tellDesktop()
{
    if (m_making.valid())
    {
        m_making.wait(); // it only has to return
    }

    start();
}

// What this desktop can do now.
Json DeskController::status()
{
    lookAtDesktop();
    Json s;

    if (m_offer)
    {
        s.set("id", id()); // still at it
    }

    if (!m_desktop)
    {
        return s.set("state", "unknown");
    }

    const desk::Permissions p = m_desktop->permissions();
    // what the system can still ask the person for is not a reason to refuse yet
    const auto reason = [&p](const std::string& why)
    {
        return p.canAsk && !why.starts_with("unsupported") ? std::string() : why;
    };

    return s.set("state", desk::SessionStates::name(m_desktop->sessionState()))
        .set("view", reason(p.view))
        .set("control", reason(p.control));
}

void DeskController::onOffer(client::DeskClient* from, const Json& offer)
{
    if (from == m_from && m_offer && offer["id"].asString() != id())
    { // the agent dropped it
        if (m_consent)
        {
            ++m_turn;
            m_consent->deny();
        }

        if (running())
        {
            return endAll(); // its end clears the rest
        }

        reset();
    }

    if (m_offer || m_shared || !offer.isObject() || offer["stage"].asString() != "offered" || !m_desktop)
    {
        return;
    }

    if (m_seen.insert(offer["id"].asString()).second)
    {
        begin(from, offer);
    }
}

// Whoever answers on the agent's socket is only a messenger: the signed command says what is asked for, and the
// operating system who the messenger is.
void DeskController::begin(client::DeskClient* from, const Json& offer)
{
    std::string why;
    m_offer = client::DeskOffer::read(offer, from->servedBySystem(), base::Time::now(), &why);

    if (!m_offer)
    {
        notice(tr("A request to share this screen was refused: %1.").arg(QString::fromStdString(why)).toStdString());
        return from->answer(offer["id"].asString(), false, "denied", {});
    }

    m_from = from;
    ++m_turn;

    if (m_offer->ask)
    {
        ask();
    }
    else
    {
        allow();
    }
}

void DeskController::onLost(client::DeskClient* from)
{
    if (from == m_shared)
    {
        hideShared();
    }

    if (from != m_from)
    {
        return;
    }

    if (m_consent)
    {
        m_consent->deny();
    }

    endAll(); // without the agent nobody keeps the limits or the history
}

// The agent's helper shows this screen: all that is left to do here is to say so, and to offer the end.
void DeskController::onSharing(client::DeskClient* from, const Json& sharing)
{
    if (m_offer)
    {
        return;
    }

    if (!sharing.isObject())
    {
        if (from == m_shared)
        {
            hideShared();
        }

        return;
    }

    const QString who = QString::fromStdString(sharing["who"].asString());
    const bool live = sharing["live"].asBool(false);
    const bool control = sharing["control"].asBool(true);
    QString text = !live     ? tr("%1 is connecting…").arg(who)
                   : control ? tr("%1 sees and controls this screen").arg(who)
                             : tr("%1 sees this screen").arg(who);

    if (live && control && sharing["hold"].asBool(false))
    {
        text += QStringLiteral(". ") + wayOut(); // it may be held: only the helper knows
    }

    if (!m_shared)
    {
        m_shared = from;
        showBanner(text);
        m_banners->setCode(QString::fromStdString(sharing["code"].asString()));
    }

    m_banners->say(text);
    m_banners->setLive(live);
}

void DeskController::hideShared()
{
    m_shared = nullptr;
    reset();
}

void DeskController::later(int turn, std::function<void()> f)
{
    QMetaObject::invokeMethod(
        this,
        [this, turn, f = std::move(f)]
        {
            if (turn == m_turn)
            {
                f();
            }
        },
        Qt::QueuedConnection);
}

QString DeskController::who() const
{
    const QString name = QString::fromStdString(m_offer->signer);
    return m_offer->sure() ? name : tr("“%1” (name not verified)").arg(name);
}

void DeskController::ask()
{
    DeskConsent::Ask a;
    a.name = QString::fromStdString(m_offer->signer);
    a.verified = m_offer->sure();
    a.control = m_offer->control();
    a.holds = a.control && m_offer->hold;
    a.minutes = m_offer->minutes;
    a.desktopAsksToo = m_desktop->backend() == "wayland";
    a.pausesForYou = m_desktop->permissions().localInput;

    if (m_offer->macro())
    {
        const fleet::Macro& m = m_offer->command.macro;
        a.macro = QString::fromStdString(m.name);
        a.steps = int(m.steps.size()) * m.repeat;
        a.seconds = int((m.durationMs() + 999) / 1000);
    }

    m_consent = new DeskConsent(a, m_opt.answerSeconds);
    connect(m_consent, &DeskConsent::finished, this,
            [this, turn = m_turn, dialog = m_consent.data()](bool allowed)
            {
                dialog->deleteLater();

                if (turn != m_turn)
                {
                    return;
                }

                const bool late = dialog->unanswered();
                m_consent = nullptr;

                if (allowed)
                {
                    allow();
                }
                else
                {
                    refuse(late ? "no-answer" : "denied");
                }
            });
    m_consent->show();
    m_consent->window()->requestActivate();
}

void DeskController::refuse(const std::string& why)
{
    const std::string command = id();
    client::DeskClient* from = m_from;
    m_offer.reset();
    m_from = nullptr;
    from->answer(command, false, why, {});
}

// The banner is up before anything is captured or typed.
void DeskController::allow()
{
    const bool macro = m_offer->macro();
    showBanner(macro ? tr("%1 is playing a macro on this computer").arg(who()) : tr("%1 is connecting…").arg(who()));
    m_from->answer(id(), true, {},
                   [this, macro, turn = m_turn](const Json&, const std::string& error)
                   {
                       if (turn != m_turn)
                       {
                           return;
                       }

                       if (!error.empty())
                       {
                           return reset();
                       }

                       if (macro)
                       {
                           runMacro();
                       }
                       else
                       {
                           runSession();
                       }
                   });
}

void DeskController::showBanner(const QString& text)
{
    m_banners = std::make_unique<DeskBanners>();
    m_banners->say(text);
    connect(m_banners.get(), &DeskBanners::endRequested, this, &DeskController::endAll);
    connect(m_banners.get(), &DeskBanners::continueRequested, this,
            [this]
            {
                if (m_session)
                {
                    m_session->resumeMacro();
                }

                if (m_macro)
                {
                    m_macro->resume();
                }
            });
    m_banners->present();
}

QString DeskController::wayOut()
{
    return tr("Press Esc three times to end it.");
}

// The mouse can't press End while it is held, so the banner says what can.
QString DeskController::shownText() const
{
    if (m_held)
    {
        return tr("%1 controls this screen. Your mouse and keyboard are locked. %2").arg(who(), wayOut());
    }

    return m_offer->control() ? tr("%1 sees and controls this screen").arg(who())
                              : tr("%1 sees this screen").arg(who());
}

void DeskController::runSession()
{
    m_held = false;
    const desk::HostSession::Options o = desk_helper::OfferedSession::options(*m_offer);
    desk::HostSession::Events e;
    e.live = [this, turn = m_turn]
    {
        later(turn,
              [this]
              {
                  m_banners->say(shownText());
                  m_banners->setLive(true);
                  m_from->started(id());
              });
    };

    e.held = [this, turn = m_turn](desk::LocalInput s)
    {
        later(turn,
              [this, s]
              {
                  m_held = s == desk::LocalInput::Held;
                  m_banners->say(shownText());
              });
    };

    e.macro = [this, turn = m_turn](const desk::MacroPlayer::Progress& p)
    {
        later(turn,
              [this, p]
              {
                  onMacro(p);
              });
    };

    e.ended = [this, turn = m_turn](const desk::HostSession::Summary& s)
    {
        later(turn,
              [this, s]
              {
                  sessionEnded(s);
              });
    };

    m_session = std::make_unique<desk::HostSession>(*m_desktop, o, std::move(e));
    m_banners->setCode(QString::fromStdString(m_session->code()));
    m_from->sign(id(), m_session->publicKey(), m_session->code(),
                 [this, turn = m_turn](const Json& r, const std::string& error)
                 {
                     if (turn != m_turn || !m_session)
                     {
                         return;
                     }

                     if (!error.empty())
                     {
                         return sessionEnded({ "failed", 0, 0, 0, 0, 0 });
                     }

                     desk_helper::OfferedSession::start(m_session.get(), m_offer->command.desktop, r);
                 });
}

void DeskController::runMacro()
{
    const int turn = m_turn;
    m_macro = std::make_unique<desk::MacroRun>(
        *m_desktop, m_offer->command.macro, std::chrono::minutes(m_offer->minutes),
        [this, turn](const desk::MacroPlayer::Progress& p)
        {
            later(turn,
                  [this, p]
                  {
                      onMacro(p);
                  });
        },
        [this, turn](const desk::MacroPlayer::Progress& p)
        {
            later(turn,
                  [this, p]
                  {
                      macroEnded(p);
                  });
        });
    m_banners->setLive(true);
    m_from->started(id());
    m_macro->start();
}

void DeskController::onMacro(const desk::MacroPlayer::Progress& p)
{
    if (!m_banners)
    {
        return;
    }

    m_banners->setPaused(p.paused);

    if (p.paused)
    {
        m_banners->say(tr("You used the mouse or keyboard, so the macro stopped. Continue it?"));
    }
    else if (m_session)
    {
        m_banners->say(p.running ? tr("%1 is playing a macro").arg(who()) +
                                       (m_held ? QStringLiteral(". ") + wayOut() : QString())
                                 : shownText());
    }
    else
    {
        m_banners->say(tr("%1 is playing a macro on this computer").arg(who()));
    }
}

void DeskController::sessionEnded(const desk::HostSession::Summary& s)
{
    finish(desk_helper::OfferedSession::summary(s));
}

void DeskController::macroEnded(const desk::MacroPlayer::Progress& p)
{
    Json j;
    finish(j.set("reason", p.reason)
               .set("steps", p.steps)
               .set("of", p.of)
               .set("keys", p.keys)
               .set("clicks", p.clicks)
               .set("characters", p.characters));
}

void DeskController::finish(Json summary)
{
    client::DeskClient* from = m_from;
    const std::string command = id();
    reset();

    if (from)
    {
        from->ended(command, std::move(summary));
    }
}

void DeskController::endAll()
{
    if (m_shared)
    {
        return m_shared->endShared();
    }

    if (m_session)
    {
        m_session->end("ended-here");
    }

    if (m_macro)
    {
        m_macro->end("ended-here");
    }

    if (!running() && m_offer)
    {
        finish(Json().set("reason", "ended-here")); // allowed, but not begun yet
    }
}

void DeskController::reset()
{
    ++m_turn;
    m_session.reset(); // both let go of the keyboard and mouse before they are gone
    m_macro.reset();

    if (m_banners)
    { // this may run inside its own button's click
        m_banners->hide();
        m_banners->disconnect(this);
        m_banners.release()->deleteLater();
    }

    m_offer.reset();
    m_from = nullptr;
}

// Every start, end and refusal comes from the agent's history this way, whoever asked and however it went.
void DeskController::notice(const std::string& text)
{
    const QString t = QString::fromStdString(text);
    if (m_notifier)
    {
        m_notifier->notify(
        {
            QStringLiteral("desktop"), "desktop:" + t, tr("Screen sharing"), t, notify::Severity::Info,
            QStringLiteral("window")
        });
    }
}

} // namespace updraft::ui
