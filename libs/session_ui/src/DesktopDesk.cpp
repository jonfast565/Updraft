#include "updraft/session_ui/DesktopDesk.h"

#include "updraft/console_core/CommandSender.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/desk/Codecs.h"
#include "updraft/fleet_forms/PushPlanner.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/model/ApproverLabel.h"

#include <QDateTime>

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui
{

using fleet::DesktopGrant;

QString DesktopDesk::clean(const std::string& s)
{
    return QString::fromStdString(ApproverLabel::revealed(s));
}

QString DesktopDesk::spaced(const QString& code)
{
    return code.left(3) + QLatin1Char(' ') + code.mid(3);
} // easier to read out

QString DesktopDesk::steps(std::size_t n)
{
    return n == 1 ? DesktopDesk::tr("one step") : DesktopDesk::tr("%1 steps").arg(n);
}

DesktopDesk::DesktopDesk(ConsoleCore* core, const QString& machine, const QString& machineName, QSettings* settings,
                         QObject* parent)
    : SessionDesk(
          fleet::CommandAction::Desktop, core, machine, machineName, settings,
          {
              {},
              tr("You see the machine's screen and, if you ask for it, use its mouse and keyboard. Whoever sits there is asked first, unless the owner turned that off. They see a red banner with your name the whole time, and can end it. "
                 "The owner must have turned screen sharing on. Your approval key proves to the machine who asks."),
              tr("Ask to connect"),
              tr("The machine's screen is no longer shown here.")
          },
          parent)
{
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &DesktopDesk::showStats);
    connect(&m_pane, &DeskPane::input, this, &DesktopDesk::input);
    connect(&m_macro, &MacroForm::changed, this, &DesktopDesk::changed);
}

DesktopDesk::~DesktopDesk()
{
    newTurn();
}

void DesktopDesk::setControl(bool on)
{
    m_askControl = on;
    emit changed();
}

// A machine that does not know lighter sessions ends one before it begins.
QString DesktopDesk::reason(const QString& code) const
{
    if (m_lighter && !m_welcomed && (code == u"protocol" || code == u"disconnected"))
    {
        return tr(
            "The session did not begin. The agent there may be too old for lighter sessions: update it, or turn them off in Settings, Screen sharing.");
    }

    return reasonText(code);
}

void DesktopDesk::setWatched(bool on)
{
    m_watched = on;

    if (m_session)
    {
        m_session->setWatched(on);
    }
}

QString DesktopDesk::howToCompare(const QString& code, const QString& print) const
{
    return tr("Ask the person there to read the code in the red banner: it must be %1.\n"
              "Nobody there? Run “updraftd fingerprint --config FILE” on the machine itself: it must print %2.")
        .arg(spaced(code), print);
}

QString DesktopDesk::liveHint(bool capturing) const
{
    if (!m_canControl)
    {
        return tr("You see the screen. This session does not control it.");
    }

    if (!verified())
    {
        return tr("Compare the codes first: nothing you do here is sent yet.");
    }

    return capturing ? tr("Your keyboard goes to %1. Press %2 to get it back.").arg(m_name, DeskPane::releaseKeys())
                     : tr("Click the picture to type on %1.").arg(m_name);
}

fleet::BuiltCommand DesktopDesk::command(const fleet::SessionGrant& common, std::int64_t lastSerial)
{
    DesktopGrant grant;

    static_cast<fleet::SessionGrant&>(grant) = common;
    grant.scope = m_askControl ? DesktopGrant::Scope::Control : DesktopGrant::Scope::View;
    m_canControl = m_askControl;
    return fleet::CommandBuilder::buildDesktop(grant, m_machine.toStdString(), base::Time::now(), lastSerial,
                                               waitMinutes());
}

desk::ViewerSession::Events DesktopDesk::events()
{
    const int turn = this->turn();
    desk::ViewerSession::Events events;

    events.answered = [this, turn](const std::string& key, const std::string& code, bool known)
    {
        auto when = [this, key, code, known]
        {
            m_code = spaced(QString::fromStdString(code));
            onAnswered(key, code, known);
        };

        later(turn, std::move(when));
    };

    events.welcome = [this, turn](const desk::Messages::Welcome& greeting)
    {
        auto when = [this, greeting]
        {
            onWelcome(greeting);
        };

        later(turn, std::move(when));
    };

    events.picture = [this](const desk::ViewerSession::Shown& shown)
    {
        onPicture(shown);
    };

    events.notice = [this, turn](const std::string& code)
    {
        auto when = [this, code]
        {
            onNotice(code);
        };

        later(turn, std::move(when));
    };

    events.ended = [this, turn](const std::string& reason)
    {
        auto when = [this, reason]
        {
            onEnded(QString::fromStdString(reason));
        };

        later(turn, std::move(when));
    };

    addInputEvents(&events, turn);
    return events;
}

void DesktopDesk::addInputEvents(desk::ViewerSession::Events* events, int turn)
{
    events->pointerLook = [this, turn](const std::shared_ptr<const desk::Pointer::Look>& look)
    {
        auto when = [this, look]
        {
            m_pane.setPointerLook(look);
        };

        later(turn, std::move(when));
    };

    events->pointerAt = [this, turn](const desk::Messages::PointerAt& at)
    {
        auto when = [this, at]
        {
            m_pane.setPointerAt(at.visible, at.x, at.y);
        };

        later(turn, std::move(when));
    };

    events->macro = [this, turn](const desk::Messages::MacroState& state)
    {
        auto when = [this, state]
        {
            onMacro(state);
        };

        later(turn, std::move(when));
    };

    events->held = [this, turn](desk::LocalInput input)
    {
        auto when = [this, input]
        {
            m_held = input;
            emit changed();
        };

        later(turn, std::move(when));
    };
}

void DesktopDesk::connectTo(std::unique_ptr<sealed::Link> link, const fleet::SessionGrant& g,
                            sealed::Handshake::KeyPair keys, const std::string& knownKey)
{
    desk::ViewerSession::Options options;
    options.session = g.session;
    options.machineId = m_machine.toStdString();
    options.keys = std::move(keys);
    options.expectedKey = knownKey;
    options.lighter = m_lighter = settings()->value(kLighter, false).toBool();

    m_welcomed = false;
    m_held.reset();
    m_code.clear();
    m_displays.clear();
    m_display = 0;
    m_note.clear();
    m_session = std::make_unique<desk::ViewerSession>(std::move(link), std::move(options), events());
    m_session->setWatched(m_watched);
    m_session->start();
    showLive(false);
    m_pane.setText(tr("Waiting for %1.\n\n%2 Then the person there is asked, unless its owner turned that off.")
                       .arg(m_name, whenTold()));
    setHint(waitingHint());
}

void DesktopDesk::requested()
{
    m_pane.setText(tr("%1 has the request. If its settings say so, the person there has to allow it.").arg(m_name));
}

void DesktopDesk::accepted()
{
    m_session->confirm();

    if (!m_live)
    {
        return;
    }

    showLive(true);
    showHint();

    if (m_canControl)
    {
        emit keyboardWanted();
    }
}

void DesktopDesk::hangUp()
{
    m_session->end();
}

void DesktopDesk::drop()
{
    if (m_recorder)
    {
        stopRecording();
    }

    m_session.reset();
    m_playing = false;
    m_pane.setPointerApart(false);
    m_pane.setText({});
    showLive(false);
}

void DesktopDesk::showLive(bool live)
{
    m_live = live;
    m_pane.setControl(acts());

    if (live)
    {
        m_tick.start();
    }
    else
    {
        m_tick.stop();
        m_stats.clear();
        emit statsChanged();
    }

    emit changed();
}

void DesktopDesk::onWelcome(const desk::Messages::Welcome& w)
{
    m_poll.stop();
    m_welcomed = true;
    m_canControl = w.scope == DesktopGrant::Scope::Control;
    m_macrosAllowed = w.macros;
    m_backend = w.backend;
    m_displays.clear();

    for (const desk::Display& d : w.displays)
    {
        m_displays << (d.width > 0 ? tr("%1 (%2 × %3)").arg(clean(d.name)).arg(d.width).arg(d.height) : clean(d.name));
    }

    m_display = w.display;
    m_pane.setDisplay(w.display,
                      std::size_t(w.display) < w.displays.size() ? w.displays[std::size_t(w.display)].width : 0);
    m_pane.setPointerApart(w.pointerApart);

    const bool first = !m_live;

    showLive(true);
    showHint();

    if (first && acts())
    {
        emit keyboardWanted();
    }
}

void DesktopDesk::select(int display)
{
    if (!m_session || display < 0 || display >= m_displays.size())
    {
        return;
    }

    m_display = display;
    m_session->select(display);
    emit changed();
}

// The newest picture waits for this thread; one that is replaced before was never worth drawing.
void DesktopDesk::onPicture(const desk::ViewerSession::Shown& s)
{
    {
        const std::lock_guard lock(m_pictureLock);
        const bool waiting = m_newest != nullptr;

        m_newest = s.image;
        m_codec = s.codec;

        if (waiting)
        {
            return;
        }
    }

    const auto showLatest = [this]
    {
        showPicture();
    };

    QMetaObject::invokeMethod(this, showLatest, Qt::QueuedConnection);
}

void DesktopDesk::showPicture()
{
    desk::ImagePtr image;

    {
        const std::lock_guard lock(m_pictureLock);

        image = std::exchange(m_newest, nullptr);
    }

    if (image && image->pixels() && m_session)
    {
        m_pane.setPicture(image);
    }
}

void DesktopDesk::showStats()
{
    if (!m_session)
    {
        return;
    }

    const auto stats = m_session->stats();
    desk::Codec codec;

    {
        const std::lock_guard lock(m_pictureLock);

        codec = m_codec;
    }

    m_stats = tr("%1 fps · %2 ms · %3")
                  .arg(stats.fps, 0, 'f', 0)
                  .arg(stats.roundTripMs, 0, 'f', 0)
                  .arg(QString::fromStdString(desk::Codecs::name(codec)));
    emit statsChanged();
}

// As keys, which this computer's own system would keep for itself. There the agent has them pressed, as no program may.
QString DesktopDesk::holdAct() const
{
    if (!m_live || !m_held)
    {
        return {};
    }

    return *m_held == desk::LocalInput::Held ? tr("Unlock their input") : tr("Lock their input");
}

QString DesktopDesk::whyNotHold() const
{
    return m_held == desk::LocalInput::Cannot ? tr("This machine's own mouse and keyboard can't be locked.")
                                              : QString();
}

void DesktopDesk::toggleHold()
{
    if (!holdAct().isEmpty() && whyNotHold().isEmpty())
    {
        m_session->holdLocal(*m_held != desk::LocalInput::Held);
    }
}

void DesktopDesk::pressAttention()
{
    if (!attends())
    {
        return;
    }

    constexpr std::uint16_t keys[] = { 0xE0, 0xE2, 0x4C };

    for (const std::uint16_t k : keys)
    {
        m_session->send(desk::InputEvent::key(k, true));
    }

    for (const std::uint16_t k : keys)
    {
        m_session->send(desk::InputEvent::key(k, false));
    }
}

void DesktopDesk::input(const desk::InputEvent& e)
{
    if (!m_session)
    {
        return;
    }

    m_session->send(e);

    if (!m_recorder)
    {
        return;
    }

    m_recorder->add(e, desk::Clock::now());

    if (m_recorder->full())
    {
        stopRecording();
    }
}

void DesktopDesk::say(const QString& note)
{
    m_note = note;
    emit changed();
}

QString DesktopDesk::whyNotRecord() const
{
    if (!m_live)
    {
        return tr("Recording needs a session that controls the screen.");
    }

    if (!m_canControl)
    {
        return tr("This session does not control the screen.");
    }

    return verified() ? QString() : tr("Compare the codes first.");
}

QString DesktopDesk::whyNotPlay() const
{
    if (m_playing)
    {
        return {};
    }

    if (!m_live)
    {
        return tr("Playing needs a session that controls the screen.");
    }

    if (const QString why = whyNotRecord(); !why.isEmpty())
    {
        return why;
    }

    if (m_recorder)
    {
        return tr("Stop recording first.");
    }

    return m_macrosAllowed ? m_macro.whyNot() : reasonText(QStringLiteral("macros-off"));
}

QString DesktopDesk::whyNotSend() const
{
    if (const RoleGate* gate = m_core->session()->gate(); !gate->may("operator"))
    {
        return gate->why("operator");
    }

    if (m_recorder)
    {
        return tr("Stop recording first.");
    }

    if (const QString why = m_macro.whyNot(); !why.isEmpty())
    {
        return why;
    }

    return waitProblem().isEmpty() ? QString() : tr("Say how long the request is valid.");
}

void DesktopDesk::replacing(std::function<void()> then)
{
    if (m_macro.empty())
    {
        return then();
    }

    sure()->ask({ tr("Replace the macro?"), tr("The one in the form is lost unless you saved it."), tr("Replace") },
                std::move(then));
}

void DesktopDesk::openMacro()
{
    const auto then = [this]
    {
        m_macro.open();
    };

    replacing(then);
}

void DesktopDesk::record()
{
    if (m_recorder)
    {
        return stopRecording();
    }

    if (!whyNotRecord().isEmpty())
    {
        return;
    }

    const auto then = [this]
    {
        startRecording();
    };

    replacing(then);
}

void DesktopDesk::startRecording()
{
    if (!whyNotRecord().isEmpty())
    {
        return; // it may have ended while the question was open
    }

    m_recorder.emplace(std::max(0, m_display));
    say(tr("Recording. What you do on the picture becomes the macro."));
    emit keyboardWanted();
}

void DesktopDesk::stopRecording()
{
    const auto result = m_recorder->finish(
        tr("Recorded %1").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd hh:mm"))).toStdString());

    m_recorder.reset();

    if (!result)
    {
        return say(tr("Nothing was recorded."));
    }

    m_macro.load(*result);
    say(tr("Recorded %1. What you typed is in it as keys: do not keep passwords in a macro.")
            .arg(steps(result->steps.size())));
}

void DesktopDesk::play()
{
    if (m_playing && m_session)
    {
        return m_session->stopMacro();
    }

    if (!whyNotPlay().isEmpty())
    {
        return;
    }

    if (const auto macro = m_macro.macro())
    {
        m_session->playMacro(fleet::Macro::toJson(*macro).dump());
    }
}

void DesktopDesk::onNotice(const std::string& code)
{
    say(code == "macro-invalid"   ? tr("The machine did not accept this macro.")
        : code == "macro-busy"    ? tr("A macro is already playing.")
        : code == "input-refused" ? tr("The machine's system refused the input.")
                                  : reason(QString::fromStdString(code)));
}

void DesktopDesk::onMacro(const desk::Messages::MacroState& s)
{
    m_playing = s.running;

    if (s.paused)
    {
        return say(
            tr("Paused at step %1 of %2: the person there used the mouse or keyboard.").arg(s.steps + 1).arg(s.of));
    }

    if (s.running)
    {
        return say(tr("Playing…"));
    }

    const QString how = s.reason == "done" ? tr("It finished.") : reason(QString::fromStdString(s.reason));

    say(tr("%1 of %2 steps. %3").arg(s.steps).arg(s.of).arg(how));
}

void DesktopDesk::send()
{
    const auto macro = whyNotSend().isEmpty() ? m_macro.macro() : std::nullopt;

    if (!macro)
    {
        return;
    }

    PushTarget target;
    target.machines = { m_machine.toStdString() };
    const auto built = fleet::CommandBuilder::buildMacro(*macro, target, base::Time::now(),
                                                         m_core->sender()->lastSerial(), waitMinutes());

    if (!built.command)
    {
        return say(QString::fromStdString(built.error));
    }

    const QString summary =
        tr("Plays “%1” on %2, without a session: %3.").arg(clean(macro->name), m_name, m_macro.length());

    auto done = [this, self = QPointer(this)](bool, const QString& message)
    {
        if (self)
        {
            say(message);
        }
    };

    requestHere(built, summary, std::move(done));
}

QString DesktopDesk::reasonText(const QString& code)
{
    static const QString prepare =
        tr("On Linux, run the script template “Prepare a Linux desktop for remote control” there.");
    static const QHash<QString, QString> words
    {
        {
            "desktop-off",
            tr("The machine's owner has not turned screen sharing on (desktop.enabled in its agent's settings).")
        },
        {
            "control-off",
            tr("The machine's owner allows seeing its screen, but not controlling it (desktop.control).")
        },
        {
            "macros-off",
            tr("The machine's owner does not allow macros (desktop.macros).")
        },
        {
            "relay-host",
            tr("The machine only uses a relay on its own fleet server's address.")
        },
        {
            "busy",
            tr("The machine is already sharing its screen or playing a macro.")
        },
        {
            "no-tray",
            tr("The Updraft app is not running there. Open it on that machine, and let it start at login.")
        },
        {
            "no-user",
            tr("Nobody is logged in at the machine's screen.")
        },
        {
            "locked",
            tr("The machine's screen is locked.")
        },
        {
            "session-unknown",
            tr("The machine cannot tell whether its screen is locked, so it does not share it.")
        },
        {
            "view-unsupported",
            tr("The machine's desktop does not support screen sharing. %1").arg(prepare)
        },
        {
            "control-unsupported",
            tr("The machine's desktop does not support being controlled. Try to only see its screen. %1").arg(prepare)
        },
        {
            "denied",
            tr("The person at the machine said no.")
        },
        {
            "no-answer",
            tr("Nobody at the machine answered.")
        },
        {
            "tray-gone",
            tr("The Updraft app went away on the machine.")
        },
        {
            "no-helper",
            tr("The machine could not share its screen without anybody there.")
        },
        {
            "helper-gone",
            tr("The machine stopped sharing its screen. After signing in or out there, connect again.")
        },
        {
            "session-moved",
            tr("Another person's session came to the machine's screen. Connect again.")
        },
        {
            "ended-here",
            tr("The person at the machine ended it.")
        },
        {
            "ended-by-viewer",
            tr("You ended the session.")
        },
        {
            "expired",
            tr("The time allowed for the session is up.")
        },
        {
            "no-permission",
            tr("The machine's system did not allow it. On a Mac, Updraft must be allowed in Privacy & Security there.")
        },
        {
            "declined",
            tr("The person said no when the machine's desktop asked.")
        },
        {
            "no-interaction",
            tr("The machine's desktop asks too, and control was not allowed there. On GNOME, “Allow Remote Interaction” must be on.")
        },
        {
            "portal-closed",
            tr("The machine's desktop ended the sharing.")
        },
        {
            "capture",
            tr("The machine's screen could not be captured. On old Windows, no DOS program may fill the screen. %1")
                .arg(prepare)
        },
        {
            "disconnected",
            tr("The connection was lost.")
        },
        {
            "timeout",
            tr("The machine stopped answering.")
        },
        {
            "unreachable",
            tr("The desktop relay cannot be reached.")
        },
        {
            "tls",
            tr("The desktop relay's certificate is not trusted.")
        },
        {
            "refused",
            tr("The desktop relay does not know this session any more.")
        },
        {
            "taken",
            tr("Someone else is already in this session.")
        },
        {
            "tampered",
            tr("The connection was tampered with on its way, so it was ended.")
        },
        {
            "protocol",
            tr("The other side sent something this console does not understand.")
        },
        {
            "not-the-machine",
            tr("What answered is not this machine: its signature is wrong. Nothing was sent to it.")
        },
        {
            "codes-differ",
            tr("The codes differ, so what answered was not this machine. Nothing you typed was sent. Someone may be in between: check the fleet server.")
        },
        {
            "interrupted",
            tr("The person at the machine used the mouse or keyboard.")
        },
        {
            "input",
            tr("The machine's system refused the input.")
        },
        {
            "unsupported",
            tr("The two sides have no video format in common.")
        }
    };

    return words.value(code, code.isEmpty() ? tr("The session ended.") : tr("The session ended (%1).").arg(code));
}

} // namespace updraft::fleet_ui
