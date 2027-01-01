#include "updraft/ui/DeskController.h"

#include "updraft/base/AppPaths.h"
#include "updraft/desk/Backends.h"
#include "updraft/desk/SessionStates.h"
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
        auto otherClient = std::make_unique<client::DeskClient>(m_reactor, name.toStdString());
        client::DeskClient* from = otherClient.get();
        client::DeskClient::Listener listener;

        listener.status = [this]
        {
            return status();
        };

        listener.offer = [this, from](const Json& o)
        {
            onOffer(from, o);
        };

        listener.notice = [this](const std::string& t)
        {
            notice(t);
        };

        listener.sharing = [this, from](const Json& s)
        {
            onSharing(from, s);
        };

        listener.lost = [this, from]
        {
            onLost(from);
        };

        otherClient->setListener(std::move(listener));
        otherClient->setEvery(std::chrono::milliseconds(m_opt.helloMs));

        if (m_opt.serverLookup)
        {
            otherClient->setServerLookup(m_opt.serverLookup);
        }

        if (m_opt.systemCheck)
        {
            otherClient->setSystemCheck(m_opt.systemCheck);
        }

        m_clients.push_back(std::move(otherClient));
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

// The backend is made in the background, as a Wayland portal may take its time to answer. One that cannot do everything
// is made again now and then: what was missing may have been installed or started since.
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
        if (const desk::Permissions permissions = m_desktop->permissions();
            !lacks(permissions.view) && !lacks(permissions.control))
        {
            return;
        }
    }

    m_lookedAt = now;

    auto work = [this, make = m_opt.desktop]
    {
        auto made = make();

        QMetaObject::invokeMethod(this, &DeskController::tellDesktop, Qt::QueuedConnection);
        return made;
    };

    m_making = std::async(std::launch::async, std::move(work));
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

    Json json;

    if (m_offer)
    {
        json.set("id", id()); // still at it
    }

    if (!m_desktop)
    {
        return json.set("state", "unknown");
    }

    const desk::Permissions permissions = m_desktop->permissions();

    // what the system can still ask the person for is not a reason to refuse yet
    const auto reason = [&permissions](const std::string& why)
    {
        return permissions.canAsk && !why.starts_with("unsupported") ? std::string() : why;
    };

    return json.set("state", desk::SessionStates::name(m_desktop->sessionState()))
        .set("view", reason(permissions.view))
        .set("control", reason(permissions.control));
}

void DeskController::onOffer(client::DeskClient* from, const Json& offer)
{
    if (from == m_from && m_offer && offer["id"].asString() != id())
    {
        // the agent dropped it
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
    QString text =
        !live ? tr("%1 is connecting…").arg(who)
              : doingText(who, { control, sharing["hears"].asBool(false), false, sharing["speaks"].asBool(false) });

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
    auto runIfCurrent = [this, turn, f = std::move(f)]
    {
        if (turn == m_turn)
        {
            f();
        }
    };

    QMetaObject::invokeMethod(this, std::move(runIfCurrent), Qt::QueuedConnection);
}

QString DeskController::who() const
{
    const QString name = QString::fromStdString(m_offer->signer);

    return m_offer->sure() ? name : tr("“%1” (name not verified)").arg(name);
}

void DeskController::ask()
{
    DeskConsent::Ask ask;
    ask.name = QString::fromStdString(m_offer->signer);
    ask.verified = m_offer->sure();
    ask.control = m_offer->control();
    ask.holds = ask.control && m_offer->hold;
    ask.sound = m_offer->sound();
    ask.minutes = m_offer->minutes;
    ask.desktopAsksToo = m_desktop->backend() == "wayland";
    ask.pausesForYou = m_desktop->permissions().localInput;

    if (m_offer->macro())
    {
        const fleet::Macro& macro = m_offer->command.macro;

        ask.macro = QString::fromStdString(macro.name);
        ask.steps = int(macro.steps.size()) * macro.repeat;
        ask.seconds = int((macro.durationMs() + 999) / 1000);
    }

    m_consent = new DeskConsent(ask, m_opt.answerSeconds);

    const auto onFinished = [this, turn = m_turn, dialog = m_consent.data()](bool allowed)
    {
        dialog->deleteLater();

        if (turn != m_turn)
        {
            return;
        }

        const bool late = dialog->unanswered();
        const bool onlySeeing = dialog->onlySeeing();

        m_consent = nullptr;

        if (allowed)
        {
            allow(onlySeeing);
        }
        else
        {
            refuse(late ? "no-answer" : "denied");
        }
    };

    connect(m_consent, &DeskConsent::finished, this, onFinished);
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
void DeskController::allow(bool onlySeeing)
{
    if (onlySeeing)
    {
        m_offer->narrow();
    }

    const bool macro = m_offer->macro();

    showBanner(macro ? tr("%1 is playing a macro on this computer").arg(who()) : tr("%1 is connecting…").arg(who()));

    auto cancelled = [this, macro, turn = m_turn](const Json&, const std::string& error)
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
    };

    if (onlySeeing)
    {
        return m_from->allowSeeing(id(), std::move(cancelled));
    }

    m_from->answer(id(), true, {}, std::move(cancelled));
}

void DeskController::showBanner(const QString& text)
{
    m_banners = std::make_unique<DeskBanners>();
    m_banners->say(text);
    connect(m_banners.get(), &DeskBanners::endRequested, this, &DeskController::endAll);

    const auto onContinueRequested = [this]
    {
        if (m_session)
        {
            m_session->resumeMacro();
        }

        if (m_macro)
        {
            m_macro->resume();
        }
    };

    connect(m_banners.get(), &DeskBanners::continueRequested, this, onContinueRequested);

    const auto onMicrophoneOff = [this]
    {
        if (m_session)
        {
            m_session->endMicrophone();
        }
    };

    connect(m_banners.get(), &DeskBanners::microphoneOffRequested, this, onMicrophoneOff);
    m_banners->present();
}

QString DeskController::wayOut()
{
    return tr("Press Esc three times to end it.");
}

// The mouse can't press End while it is held, so the banner says what can.
QString DeskController::shownText() const
{
    const QString all = doingText(who(), m_doing);

    return m_held ? tr("%1. Your mouse and keyboard are locked. %2").arg(all, wayOut()) : all;
}

// All that goes on, in one sentence.
QString DeskController::doingText(const QString& who, const client::DeskClient::Doing& doing)
{
    QStringList does{ doing.controls ? tr("sees and controls this screen") : tr("sees this screen") };

    if (doing.hears)
    {
        does << tr("hears what it plays");
    }

    if (doing.listens)
    {
        does << tr("listens to your microphone");
    }

    if (doing.speaks)
    {
        does << tr("can talk to you");
    }

    return who + QLatin1Char(' ') + does.join(QStringLiteral(", "));
}

void DeskController::onDoing()
{
    m_banners->say(shownText());
    m_banners->setMicrophone(m_doing.listens);
    m_from->now(id(), m_doing);
}

void DeskController::addSoundEvents(desk::HostSession::Events* events)
{
    events->sounds = [this, turn = m_turn](desk::SoundLine line, bool on)
    {
        auto when = [this, line, on]
        {
            desk_helper::OfferedSession::note(&m_doing, line, on);
            onDoing();
        };

        later(turn, std::move(when));
    };

    events->microphone = [this, turn = m_turn](bool asking)
    {
        auto when = [this, asking]
        {
            askMicrophone(asking);
        };

        later(turn, std::move(when));
    };
}

// Each time anew, whatever was allowed at the start.
void DeskController::askMicrophone(bool asking)
{
    if (m_hears)
    {
        m_hears->disconnect(this);
        m_hears->deny();
        m_hears->deleteLater();
        m_hears = nullptr;
    }

    if (!asking || !m_session)
    {
        return;
    }

    DeskConsent::Ask ask;
    ask.name = QString::fromStdString(m_offer->signer);
    ask.verified = m_offer->sure();
    ask.microphone = true;

    m_hears = new DeskConsent(ask, m_opt.answerSeconds);

    const auto onFinished = [this, dialog = m_hears.data()](bool allowed)
    {
        dialog->deleteLater();
        m_hears = nullptr;

        if (m_session)
        {
            m_session->answerMicrophone(allowed);
        }
    };

    connect(m_hears, &DeskConsent::finished, this, onFinished);
    m_hears->show();
    m_hears->window()->requestActivate();
}

void DeskController::runSession()
{
    m_held = false;
    m_doing = {};

    desk::HostSession::Options options = desk_helper::OfferedSession::options(*m_offer);
    options.sound = m_opt.sound;

    desk::HostSession::Events events;

    events.live = [this, turn = m_turn]
    {
        const auto when = [this]
        {
            m_banners->say(shownText());
            m_banners->setLive(true);
            m_from->started(id());
        };

        later(turn, when);
    };

    events.controlled = [this, turn = m_turn](bool on)
    {
        auto when = [this, on]
        {
            m_doing.controls = on;
            onDoing();
        };

        later(turn, std::move(when));
    };

    addSoundEvents(&events);

    events.held = [this, turn = m_turn](desk::LocalInput s)
    {
        auto when = [this, s]
        {
            m_held = s == desk::LocalInput::Held;
            m_banners->say(shownText());
        };

        later(turn, std::move(when));
    };

    events.macro = [this, turn = m_turn](const desk::MacroPlayer::Progress& p)
    {
        auto when = [this, p]
        {
            onMacro(p);
        };

        later(turn, std::move(when));
    };

    events.ended = [this, turn = m_turn](const desk::HostSession::Summary& s)
    {
        auto when = [this, s]
        {
            sessionEnded(s);
        };

        later(turn, std::move(when));
    };

    m_session = std::make_unique<desk::HostSession>(*m_desktop, options, std::move(events));
    m_banners->setCode(QString::fromStdString(m_session->code()));

    auto done = [this, turn = m_turn](const Json& r, const std::string& error)
    {
        if (turn != m_turn || !m_session)
        {
            return;
        }

        if (!error.empty())
        {
            return sessionEnded({ "failed" });
        }

        desk_helper::OfferedSession::start(m_session.get(), m_offer->command.desktop, r);
    };

    m_from->sign(id(), m_session->publicKey(), m_session->code(), std::move(done));
}

void DeskController::runMacro()
{
    const int turn = m_turn;

    auto onMacroStep = [this, turn](const desk::MacroPlayer::Progress& p)
    {
        auto when = [this, p]
        {
            onMacro(p);
        };

        later(turn, std::move(when));
    };

    auto onMacroEnd = [this, turn](const desk::MacroPlayer::Progress& p)
    {
        auto when = [this, p]
        {
            macroEnded(p);
        };

        later(turn, std::move(when));
    };

    m_macro =
        std::make_unique<desk::MacroRun>(*m_desktop, m_offer->command.macro, std::chrono::minutes(m_offer->minutes),
                                         std::move(onMacroStep), std::move(onMacroEnd));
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
    Json json;

    finish(json.set("reason", p.reason)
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
    askMicrophone(false);
    m_session.reset(); // both let go of the keyboard and mouse before they are gone
    m_macro.reset();

    if (m_banners)
    {
        // this may run inside its own button's click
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
    const QString otherText = QString::fromStdString(text);
    if (m_notifier)
    {
        m_notifier->notify(
        {
            QStringLiteral("desktop"), "desktop:" + otherText, tr("Screen sharing"), otherText, notify::Severity::Info,
            QStringLiteral("window")
        });
    }
}

} // namespace updraft::ui
