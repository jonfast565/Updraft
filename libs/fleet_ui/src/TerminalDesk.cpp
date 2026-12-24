#include "updraft/fleet_ui/TerminalDesk.h"
#include "updraft/fleet/CommandKeys.h"
#include "updraft/fleet_ui/TerminalWindow.h"

#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui {

namespace {

// Text the machine sent, safe to read.
QString clean(const std::string &s) { return QString::fromStdString(fleet::SignerLabel::revealed(s)); }

} // namespace

TerminalDesk::TerminalDesk(ConsoleCore *core, const QString &machine, const QString &machineName, QSettings *settings, QObject *parent)
    : SessionDesk(fleet::CommandAction::Terminal, core, machine, machineName, settings,
                  {tr("A shell with the agent's rights: usually root, or SYSTEM on Windows."),
                   tr("The machine's owner must have turned terminals on. The machine gets a signed request, and its history says who opened a "
                      "terminal and for how long, not what was typed.\n\nAn agent from before there were terminals does not answer: update that one first."),
                   tr("Open the terminal"), tr("Written into the machine's history."), tr("Give your name: it goes into the machine's history."),
                   tr("The shell ends, and what runs in it.")}, parent)
{
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &TerminalDesk::showStats);
    connect(&m_pane, &TerminalPane::typed, this, &TerminalDesk::onTyped);
    connect(&m_pane, &TerminalPane::pasteRequested, this, &TerminalDesk::onPaste);
    connect(&m_pane, &TerminalPane::resized, this, [this](int cols, int rows) { if (m_session) m_session->resize(cols, rows); });
    connect(&m_pane, &TerminalPane::titleChanged, this, [this](const QString &t) {
        m_programsTitle = clean(t.toStdString());
        emit titleChanged();
    });
}

TerminalDesk::~TerminalDesk() { newTurn(); }

// The machine's name stays first: the rest is the program's.
QString TerminalDesk::title() const { return m_programsTitle.isEmpty() ? tr("%1 — Terminal").arg(m_name) : tr("%1 — Terminal — %2").arg(m_name, m_programsTitle); }

QString TerminalDesk::reason(const QString &code) const
{
    if (code != u"exited" || !m_exitCode || *m_exitCode == 0) return TerminalWindow::reasonText(code);
    return tr("The shell ended with code %1.").arg(*m_exitCode);
}

QString TerminalDesk::howToCompare(const QString &, const QString &print) const
{
    return tr("Run “updraftd desk-fingerprint --config FILE” on the machine itself: it must print %1.\n"
              "Do not go by what the fleet server or anyone on this connection says.").arg(print);
}

QString TerminalDesk::liveHint(bool capturing) const
{
    return capturing ? tr("Your keyboard goes to %1. Press %2 to get it back.").arg(m_name, TerminalPane::releaseKeys()) : tr("Click the terminal to type on %1.").arg(m_name);
}

fleet::BuiltCommand TerminalDesk::command(const fleet::SessionGrant &common, std::int64_t lastSerial)
{
    fleet::TerminalGrant g;
    static_cast<fleet::SessionGrant &>(g) = common;
    return fleet::CommandBuilder::buildTerminal(g, operatorName().toStdString(), m_machine.toStdString(), base::Time::now(), lastSerial, waitMinutes());
}

terminal::ViewerSession::Events TerminalDesk::events()
{
    const int turn = this->turn();
    terminal::ViewerSession::Events e;
    e.answered = [this, turn](const std::string &key, const std::string &code, bool known) {
        later(turn, [this, key, code, known] {
            onAnswered(key, code, known);
            if (!known) m_pane.setText(tr("%1 answered. The shell starts once you have compared its key.").arg(m_name));
        });
    };
    e.welcome = [this, turn](const terminal::Messages::Welcome &w) { later(turn, [this, w] { onWelcome(w); }); };
    e.output = [this](const std::string &data) { onOutput(data); };
    e.ended = [this, turn](const std::string &reason, std::optional<int> code) {
        later(turn, [this, reason, code] {
            m_exitCode = code;
            showOutput();          // its last words
            onEnded(QString::fromStdString(reason));
        });
    };
    return e;
}

void TerminalDesk::connectTo(std::unique_ptr<sealed::Link> link, const fleet::SessionGrant &g, sealed::Handshake::KeyPair keys, const std::string &knownKey)
{
    m_shown = false;
    m_exitCode.reset();
    m_note.clear();
    m_who.clear();
    m_shell.clear();
    m_programsTitle.clear();
    m_pane.reset();
    const QSize grid = m_pane.grid();
    terminal::ViewerSession::Options o;
    o.session = g.session;
    o.machineId = m_machine.toStdString();
    o.keys = std::move(keys);
    o.pinnedKey = knownKey;
    o.cols = grid.width();
    o.rows = grid.height();
    {
        const std::lock_guard lock(m_outputLock);
        m_output.clear();
    }
    m_session = std::make_unique<terminal::ViewerSession>(std::move(link), std::move(o), events());
    m_session->start();
    m_pane.setText(tr("Waiting for %1.\n\n%2").arg(m_name, whenTold()));
    setLive(false);
    setHint(waitingHint());
    emit titleChanged();
}

void TerminalDesk::requested()
{
    if (!verifying()) m_pane.setText(tr("%1 has the request and is connecting.").arg(m_name));
}

void TerminalDesk::accepted()
{
    m_pane.setText(tr("Starting the shell on %1.").arg(m_name));
    m_session->confirm();
}

void TerminalDesk::onWelcome(const terminal::Messages::Welcome &w)
{
    m_poll.stop();
    m_ends = QDateTime::currentMSecsSinceEpoch() + std::int64_t(w.seconds) * 1000;
    m_shell = clean(w.shell);
    m_who = tr("%1 on %2 · %3").arg(clean(w.account), m_name, m_shell.mid(std::max(m_shell.lastIndexOf(QLatin1Char('/')), m_shell.lastIndexOf(QLatin1Char('\\'))) + 1));
    m_pane.setText({});
    m_shown = true;
    setLive(true);
    emit keyboardWanted();
    showHint();
    showStats();
}

// The machine sends no more than this window has taken, so what waits here stays small.
void TerminalDesk::onOutput(const std::string &data)
{
    {
        const std::lock_guard lock(m_outputLock);
        const bool waiting = !m_output.empty();
        m_output += data;
        if (waiting) return;
    }
    QMetaObject::invokeMethod(this, [this] { showOutput(); }, Qt::QueuedConnection);
}

void TerminalDesk::showOutput()
{
    std::string data;
    {
        const std::lock_guard lock(m_outputLock);
        data = std::exchange(m_output, {});
    }
    if (data.empty() || !m_session) return;
    m_pane.write(data);
    m_session->consumed(data.size());
}

void TerminalDesk::onTyped(const QByteArray &bytes)
{
    if (m_live && !m_session->input({bytes.constData(), std::size_t(bytes.size())})) setHint(tr("%1 is not taking any more input just now. The last of it was not sent.").arg(m_name));
}

void TerminalDesk::paste() { onPaste(QGuiApplication::clipboard()->text()); }

// A line that is pasted runs at once, and what was copied may not be what was seen.
void TerminalDesk::onPaste(const QString &text)
{
    if (!m_live || text.isEmpty()) return;
    const auto lines = text.count(QLatin1Char('\n')) + text.count(QLatin1Char('\r')) - text.count(QStringLiteral("\r\n"));
    if (lines == 0) return m_pane.paste(text);
    m_pending = text;
    QString first = text.trimmed();
    first.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n')).replace(QLatin1Char('\n'), QStringLiteral(" ⏎ "));
    if (first.size() > 160) first = first.left(160) + QStringLiteral("…");
    m_pasteQuestion = (lines == 1 ? tr("This text has a line break, so it may run at once:") : tr("This text has %1 line breaks, so its lines may run at once:").arg(lines)) + QLatin1Char('\n') + clean(first.toStdString());
    emit pasteChanged();
}

void TerminalDesk::answerPaste(bool yes)
{
    const QString text = std::exchange(m_pending, {});
    emit keyboardWanted();   // before the question goes, and its buttons with it
    m_pasteQuestion.clear();
    if (yes && m_live) m_pane.paste(text);
    emit pasteChanged();
}

void TerminalDesk::showStats()
{
    if (!m_session) return;
    const auto left = std::max<std::int64_t>(0, m_ends - QDateTime::currentMSecsSinceEpoch()) / 1000;
    const QString time = left >= 120 ? tr("%1 minutes left").arg(left / 60) : tr("%1 seconds left").arg(left);
    m_stats = tr("%1 · %2 ms").arg(time).arg(m_session->roundTripMs(), 0, 'f', 0);
    emit statsChanged();
}

void TerminalDesk::setLive(bool live)
{
    m_live = live;
    m_pane.setActive(live);
    if (live) m_tick.start();
    else {
        m_tick.stop();
        m_stats.clear();
        m_pasteQuestion.clear();
        m_pending.clear();
        emit pasteChanged();
        emit statsChanged();
    }
    emit changed();
}

void TerminalDesk::hangUp() { m_session->end(); }

void TerminalDesk::drop()
{
    m_session.reset();
    setLive(false);
}

// What the terminal showed stays, with the reason above it, until the next one is asked for.
void TerminalDesk::fail(const QString &why)
{
    if (!m_shown) return SessionDesk::fail(why);
    m_note = why;
    setHint(tr("What it showed stays here until you close the window."));
}

void TerminalDesk::again()
{
    if (!mayAsk()) return;
    m_shown = false;
    m_note.clear();
    fail({});
}

} // namespace updraft::fleet_ui
