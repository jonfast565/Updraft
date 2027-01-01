#include "updraft/session_ui/TerminalDesk.h"

#include "updraft/fleet/CommandBuilder.h"
#include "updraft/model/ApproverLabel.h"

#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui
{

// Text the machine sent, safe to read.
QString TerminalDesk::clean(const std::string& s)
{
    return QString::fromStdString(ApproverLabel::revealed(s));
}

TerminalDesk::TerminalDesk(ConsoleCore* core, const QString& machine, const QString& machineName, QSettings* settings,
                           QObject* parent)
    : SessionDesk(fleet::CommandAction::Terminal, core, machine, machineName, settings,
                  {
                      {
                          tr("A shell with the agent's rights: usually root, or SYSTEM on Windows"),
                          tr("The history keeps who and how long, not what was typed")
                      },
                      {
                          tr("The owner must have turned terminals on"),
                          tr("The request is approved with your key and shows your name")
                      },
                      tr("Open the terminal"),
                      tr("The shell ends, and what runs in it.")
                  },
                  parent)
{
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &TerminalDesk::showStats);
    connect(&m_pane, &TerminalPane::typed, this, &TerminalDesk::onTyped);
    connect(&m_pane, &TerminalPane::pasteRequested, this, &TerminalDesk::onPaste);

    const auto onResized = [this](int cols, int rows)
    {
        if (m_session)
        {
            m_session->resize(cols, rows);
        }
    };

    connect(&m_pane, &TerminalPane::resized, this, onResized);

    const auto onTitleChanged = [this](const QString& t)
    {
        m_programsTitle = clean(t.toStdString());
        emit titleChanged();
    };

    connect(&m_pane, &TerminalPane::titleChanged, this, onTitleChanged);
}

TerminalDesk::~TerminalDesk()
{
    newTurn();
}

// The machine's name stays first: the rest is the program's.
QString TerminalDesk::title() const
{
    return m_programsTitle.isEmpty() ? tr("%1 - Terminal").arg(m_name)
                                     : tr("%1 - Terminal - %2").arg(m_name, m_programsTitle);
}

QString TerminalDesk::reason(const QString& code) const
{
    if (code != u"exited" || !m_exitCode || *m_exitCode == 0)
    {
        return reasonText(code);
    }

    return tr("The shell ended with code %1.").arg(*m_exitCode);
}

QString TerminalDesk::howToCompare(const QString&, const QString& print) const
{
    return tr("Run “updraftd fingerprint --config FILE” on the machine itself: it must print %1.\n"
              "Don't rely on the fleet server or anyone on this connection.")
        .arg(print);
}

QString TerminalDesk::liveHint(bool capturing) const
{
    return capturing ? tr("Your keyboard goes to %1. Press %2 to get it back.").arg(m_name, TerminalPane::releaseKeys())
                     : tr("Click the terminal to type on %1.").arg(m_name);
}

fleet::BuiltCommand TerminalDesk::command(const fleet::SessionGrant& common, std::int64_t lastSerial)
{
    fleet::TerminalGrant grant;

    static_cast<fleet::SessionGrant&>(grant) = common;
    return fleet::CommandBuilder::buildTerminal(grant, m_machine.toStdString(), base::Time::now(), lastSerial,
                                                waitMinutes());
}

terminal::ViewerSession::Events TerminalDesk::events()
{
    const int turn = this->turn();
    terminal::ViewerSession::Events events;

    events.answered = [this, turn](const std::string& key, const std::string& code, bool known)
    {
        auto when = [this, key, code, known]
        {
            onAnswered(key, code, known);

            if (!known)
            {
                m_pane.setText(tr("%1 answered. The shell starts once you have compared its key.").arg(m_name));
            }
        };

        later(turn, std::move(when));
    };

    events.welcome = [this, turn](const terminal::Messages::Welcome& w)
    {
        auto when = [this, w]
        {
            onWelcome(w);
        };

        later(turn, std::move(when));
    };

    events.output = [this](const std::string& data)
    {
        onOutput(data);
    };

    events.ended = [this, turn](const std::string& reason, std::optional<int> code)
    {
        auto when = [this, reason, code]
        {
            m_exitCode = code;
            showOutput(); // its last words
            onEnded(QString::fromStdString(reason));
        };

        later(turn, std::move(when));
    };

    return events;
}

void TerminalDesk::connectTo(std::unique_ptr<sealed::Link> link, const fleet::SessionGrant& g,
                             sealed::Handshake::KeyPair keys, const std::string& knownKey)
{
    m_shown = false;
    m_exitCode.reset();
    m_note.clear();
    m_who.clear();
    m_shell.clear();
    m_programsTitle.clear();
    m_pane.reset();

    const QSize grid = m_pane.grid();
    terminal::ViewerSession::Options options;
    options.session = g.session;
    options.machineId = m_machine.toStdString();
    options.keys = std::move(keys);
    options.expectedKey = knownKey;
    options.cols = grid.width();
    options.rows = grid.height();

    {
        const std::lock_guard lock(m_outputLock);

        m_output.clear();
    }

    m_session = std::make_unique<terminal::ViewerSession>(std::move(link), std::move(options), events());
    m_session->start();
    m_pane.setText(tr("Waiting for %1\n%2").arg(m_name, whenTold()));
    setLive(false);
    setHint(waitingHint());
    emit titleChanged();
}

void TerminalDesk::requested()
{
    if (!verifying())
    {
        m_pane.setText(tr("%1 has the request and is connecting.").arg(m_name));
    }
}

void TerminalDesk::accepted()
{
    m_pane.setText(tr("Starting the shell on %1.").arg(m_name));
    m_session->confirm();
}

void TerminalDesk::onWelcome(const terminal::Messages::Welcome& w)
{
    m_poll.stop();
    m_ends = QDateTime::currentMSecsSinceEpoch() + std::int64_t(w.seconds) * 1000;
    m_shell = clean(w.shell);
    m_who = tr("%1 on %2 · %3")
                .arg(clean(w.account), m_name,
                     m_shell.mid(
                         std::max(m_shell.lastIndexOf(QLatin1Char('/')), m_shell.lastIndexOf(QLatin1Char('\\'))) + 1));
    m_pane.setText({});
    m_shown = true;
    setLive(true);
    emit keyboardWanted();
    showHint();
    showStats();
}

// The machine sends no more than this window has taken, so what waits here stays small.
void TerminalDesk::onOutput(const std::string& data)
{
    {
        const std::lock_guard lock(m_outputLock);
        const bool waiting = !m_output.empty();

        m_output += data;

        if (waiting)
        {
            return;
        }
    }

    const auto showLater = [this]
    {
        showOutput();
    };

    QMetaObject::invokeMethod(this, showLater, Qt::QueuedConnection);
}

void TerminalDesk::showOutput()
{
    std::string data;

    {
        const std::lock_guard lock(m_outputLock);

        data = std::exchange(m_output, {});
    }

    if (data.empty() || !m_session)
    {
        return;
    }

    m_pane.write(data);
    m_session->consumed(data.size());
}

void TerminalDesk::onTyped(const QByteArray& bytes)
{
    if (m_live && !m_session->input({ bytes.constData(), std::size_t(bytes.size()) }))
    {
        setHint(tr("%1 is not taking any more input just now. The last of it was not sent.").arg(m_name));
    }
}

void TerminalDesk::paste()
{
    onPaste(QGuiApplication::clipboard()->text());
}

// A line that is pasted runs at once, and what was copied may not be what was seen.
void TerminalDesk::onPaste(const QString& text)
{
    if (!m_live || text.isEmpty())
    {
        return;
    }

    const auto lines =
        text.count(QLatin1Char('\n')) + text.count(QLatin1Char('\r')) - text.count(QStringLiteral("\r\n"));

    if (lines == 0)
    {
        return m_pane.paste(text);
    }

    m_pending = text;

    QString first = text.trimmed();

    first.replace(QStringLiteral("\r\n"), QStringLiteral("\n"))
        .replace(QLatin1Char('\r'), QLatin1Char('\n'))
        .replace(QLatin1Char('\n'), QStringLiteral(" ⏎ "));

    if (first.size() > 160)
    {
        first = first.left(160) + QStringLiteral("…");
    }

    m_pasteQuestion = (lines == 1 ? tr("This text has a line break, so it may run at once:")
                                  : tr("This text has %1 line breaks, so its lines may run at once:").arg(lines)) +
                      QLatin1Char('\n') + clean(first.toStdString());
    emit pasteChanged();
}

void TerminalDesk::answerPaste(bool yes)
{
    const QString text = std::exchange(m_pending, {});

    emit keyboardWanted(); // before the question goes, and its buttons with it
    m_pasteQuestion.clear();

    if (yes && m_live)
    {
        m_pane.paste(text);
    }

    emit pasteChanged();
}

void TerminalDesk::showStats()
{
    if (!m_session)
    {
        return;
    }

    const auto left = std::max<std::int64_t>(0, m_ends - QDateTime::currentMSecsSinceEpoch()) / 1000;
    const QString time = left >= 120 ? tr("%1 minutes left").arg(left / 60) : tr("%1 seconds left").arg(left);

    m_stats = tr("%1 · %2 ms").arg(time).arg(m_session->roundTripMs(), 0, 'f', 0);
    emit statsChanged();
}

void TerminalDesk::setLive(bool live)
{
    m_live = live;
    m_pane.setActive(live);

    if (live)
    {
        m_tick.start();
    }
    else
    {
        m_tick.stop();
        m_stats.clear();
        m_pasteQuestion.clear();
        m_pending.clear();
        emit pasteChanged();
        emit statsChanged();
    }

    emit changed();
}

void TerminalDesk::hangUp()
{
    m_session->end();
}

void TerminalDesk::drop()
{
    m_session.reset();
    setLive(false);
}

// What the terminal showed stays, with the reason above it, until the next one is asked for.
void TerminalDesk::fail(const QString& why)
{
    if (!m_shown)
    {
        return SessionDesk::fail(why);
    }

    m_note = why;
    setHint(tr("What it showed stays here until you close the window."));
}

void TerminalDesk::again()
{
    if (!mayAsk())
    {
        return;
    }

    m_shown = false;
    m_note.clear();
    fail({});
}

QString TerminalDesk::reasonText(const QString& code)
{
    static const QHash<QString, QString> words
    {
        {
            "terminal-off",
            tr("The machine's owner has not turned the terminal on (terminal.enabled in its agent's settings).")
        },
        {
            "unsupported",
            tr("This machine's agent cannot open a terminal.")
        },
        {
            "cosign",
            tr("The machine's owner wants two people to approve some commands, so it opens no terminal for one person.")
        },
        {
            "relay-host",
            tr("The machine only uses a relay on its own fleet server's address.")
        },
        {
            "busy",
            tr("Someone already has a terminal open on this machine.")
        },
        {
            "no-shell",
            tr("The machine has no shell to start. Its owner can name one in terminal.shell.")
        },
        {
            "key",
            tr("The machine could not read the key it proves itself with.")
        },
        {
            "start",
            tr("The shell could not be started on the machine.")
        },
        {
            "exited",
            tr("The shell ended.")
        },
        {
            "ended-here",
            tr("The agent on the machine stopped, and the terminal with it.")
        },
        {
            "ended-by-viewer",
            tr("You ended the terminal.")
        },
        {
            "expired",
            tr("The time allowed for the terminal is up.")
        },
        {
            "no-viewer",
            tr("The machine waited for this console, which did not join in time.")
        },
        {
            "not-compared",
            tr("The machine waited for you to compare its key, and gave up. Ask again.")
        },
        {
            "disconnected",
            tr("The connection was lost. The shell on the machine was ended.")
        },
        {
            "timeout",
            tr("The machine stopped answering.")
        },
        {
            "unreachable",
            tr("The fleet server's relay cannot be reached.")
        },
        {
            "tls",
            tr("The certificate of the fleet server's relay is not trusted.")
        },
        {
            "refused",
            tr("The fleet server's relay does not know this session any more.")
        },
        {
            "taken",
            tr("Someone else is already in this session.")
        },
        {
            "tampered",
            tr("The connection was tampered with and closed.")
        },
        {
            "protocol",
            tr("The other side sent data this console can't read.")
        },
        {
            "not-the-machine",
            tr("What answered is not this machine: its signature is wrong. Nothing was sent to it.")
        },
        {
            "codes-differ",
            tr("The keys differ, so what answered was not this machine. Nothing you typed was sent. Someone may be in between: check the fleet server.")
        }
    };

    return words.value(code, code.isEmpty() ? tr("The terminal ended.") : tr("The terminal ended (%1).").arg(code));
}

} // namespace updraft::fleet_ui
