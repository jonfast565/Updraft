#include "updraft/fleet_ui/TerminalWindow.h"

#include "updraft/fleet_ui/DeskView.h"

#include <QClipboard>
#include <QDateTime>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHash>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui {

using fleet::TerminalGrant;
using ui_style::Tone;

QString TerminalWindow::reasonText(const QString &code)
{
    static const QHash<QString, QString> words{
        {"terminal-off", tr("The machine's owner has not turned the terminal on (terminal.enabled in its agent's settings).")},
        {"unsupported", tr("This machine's agent cannot open a terminal.")},
        {"cosign", tr("The machine's owner wants two people to sign some commands. One person with a terminal could do the same alone, so the machine does not open it.")},
        {"relay-host", tr("The machine only uses a relay on its own fleet server's address.")},
        {"busy", tr("Someone already has a terminal open on this machine.")},
        {"no-shell", tr("The machine has no shell to start. Its owner can name one in terminal.shell.")},
        {"key", tr("The machine could not read the key it proves itself with.")},
        {"start", tr("The shell could not be started on the machine.")},
        {"exited", tr("The shell ended.")},
        {"ended-here", tr("The agent on the machine stopped, and the terminal with it.")},
        {"ended-by-viewer", tr("You ended the terminal.")},
        {"expired", tr("The time allowed for the terminal is up.")},
        {"no-viewer", tr("The machine waited for this console, which did not join in time.")},
        {"not-compared", tr("The machine waited for you to compare its key, and gave up. Ask again.")},
        {"disconnected", tr("The connection was lost. The shell on the machine was ended.")},
        {"timeout", tr("The machine stopped answering.")},
        {"unreachable", tr("The fleet server's relay cannot be reached.")},
        {"tls", tr("The certificate of the fleet server's relay is not trusted.")},
        {"refused", tr("The fleet server's relay does not know this session any more.")},
        {"taken", tr("Someone else is already in this session.")},
        {"tampered", tr("The connection was tampered with on its way, so it was ended.")},
        {"protocol", tr("The other side sent something this console does not understand.")},
        {"not-the-machine", tr("What answered is not this machine: its signature is wrong. Nothing was sent to it.")},
        {"codes-differ", tr("The keys differ, so what answered was not this machine. Nothing you typed was sent to it. Someone may be between this console and the machine: check the fleet server.")}};
    return words.value(code, code.isEmpty() ? tr("The terminal ended.") : tr("The terminal ended (%1).").arg(code));
}

QString TerminalWindow::reason(const QString &code) const
{
    if (code != u"exited" || !m_exitCode || *m_exitCode == 0) return reasonText(code);
    return tr("The shell ended with code %1.").arg(*m_exitCode);
}

TerminalWindow::TerminalWindow(QtFleetClient *client, const QString &machine, const QString &machineName, QSettings *settings, QWidget *parent)
    : SessionWindow(fleet::CommandAction::Terminal, client, machine, machineName, settings, parent)
{
    setWindowTitle(tr("%1 — Terminal").arg(m_name));
    const Words words{tr("Open a terminal on %1").arg(m_name),
                      tr("This is a shell with all the rights of the agent there. On most machines that is the administrator: root, or SYSTEM on Windows. "
                         "The machine's owner must have turned it on. The machine gets a signed request at its next report, and its history says who opened a "
                         "terminal and for how long, not what was typed."),
                      tr("Open the terminal"), tr("Written into the machine's history"), tr("Give your name: it goes into the machine's history.")};
    addPages(startPage(words), sessionPage());
    resize(1000, 680);
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &TerminalWindow::showStats);
    showLive(false);
}

TerminalWindow::~TerminalWindow()
{
    newTurn();
    m_view->disconnect(this);   // it goes later than this, and says that it loses the keyboard
    m_session.reset();
}

QWidget *TerminalWindow::sessionPage()
{
    m_view = new TerminalView;
    m_who = new QLabel;
    m_who->setTextFormat(Qt::PlainText);
    m_who->setAccessibleName(tr("Account and shell"));
    m_stats = new QLabel;
    m_stats->setAccessibleName(tr("Time left and round trip"));
    m_stats->setProperty("muted", true);
    m_hint = new QLabel;
    m_hint->setTextFormat(Qt::PlainText);
    m_hint->setAccessibleName(tr("Where the keyboard goes"));
    m_hint->setProperty("muted", true);
    m_note = new QLabel;
    m_note->setWordWrap(true);
    m_note->setMargin(10);
    m_note->setObjectName(QStringLiteral("callout"));
    m_note->setTextFormat(Qt::PlainText);
    m_note->setAccessibleName(tr("How the terminal ended"));
    m_note->hide();
    m_copy = new QPushButton(tr("Copy"));
    m_copy->setToolTip(TerminalView::copyKeys());
    m_copy->setAccessibleName(tr("Copy the selected text"));
    m_paste = new QPushButton(tr("Paste"));
    m_paste->setToolTip(TerminalView::pasteKeys());
    m_paste->setAccessibleName(tr("Paste into the terminal"));
    m_end = new QPushButton(tr("End"));
    m_end->setAccessibleName(tr("End the terminal"));
    m_again = new QPushButton(tr("New terminal…"));
    m_again->setAccessibleName(tr("Ask for a new terminal"));
    for (QPushButton *b : {m_copy, m_paste}) b->setFocusPolicy(Qt::NoFocus);   // the keyboard stays where it is

    auto *bar = new QHBoxLayout;
    bar->setContentsMargins(12, 8, 12, 8);
    bar->setSpacing(12);
    bar->addWidget(m_who);
    bar->addWidget(m_stats);
    bar->addStretch(1);
    for (QPushButton *b : {m_copy, m_paste, m_again, m_end}) bar->addWidget(b);
    auto *foot = new QHBoxLayout;
    foot->setContentsMargins(12, 6, 12, 8);
    foot->addWidget(m_hint, 1);
    auto *page = new QWidget;
    auto *l = new QVBoxLayout(page);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
    l->addLayout(bar);
    l->addWidget(verifyPanel());
    l->addWidget(pastePanel());
    l->addWidget(m_note);
    l->addWidget(m_view, 1);
    l->addLayout(foot);

    connect(m_view, &TerminalView::typed, this, &TerminalWindow::onTyped);
    connect(m_view, &TerminalView::pasteRequested, this, &TerminalWindow::onPaste);
    connect(m_view, &TerminalView::resized, this, [this](int cols, int rows) { if (m_session) m_session->resize(cols, rows); });
    connect(m_view, &TerminalView::capturingChanged, this, &TerminalWindow::showHint);
    connect(m_view, &TerminalView::titleChanged, this, [this](const QString &t) {   // the machine's name stays first: the title is the program's
        setWindowTitle(t.isEmpty() ? tr("%1 — Terminal").arg(m_name) : tr("%1 — Terminal — %2").arg(m_name, t));
    });
    connect(m_copy, &QPushButton::clicked, m_view, &TerminalView::copy);
    connect(m_paste, &QPushButton::clicked, this, [this] { onPaste(QGuiApplication::clipboard()->text()); });
    connect(m_end, &QPushButton::clicked, this, &TerminalWindow::hangUp);
    connect(m_again, &QPushButton::clicked, this, [this] {
        m_shown = false;
        fail({});
    });
    return page;
}

QWidget *TerminalWindow::pastePanel()
{
    m_pasteBar = new QFrame;
    m_pasteBar->setObjectName(QStringLiteral("callout"));
    m_pasteText = new QLabel;
    m_pasteText->setTextFormat(Qt::PlainText);
    m_pasteText->setWordWrap(true);
    m_pasteAnyway = new QPushButton(tr("Paste"));
    m_pasteAnyway->setAccessibleName(tr("Paste all lines"));
    m_pasteCancel = new QPushButton(tr("Cancel"));
    m_pasteCancel->setAccessibleName(tr("Do not paste"));
    auto *l = new QHBoxLayout(m_pasteBar);
    l->setContentsMargins(12, 10, 12, 10);
    l->setSpacing(12);
    l->addWidget(m_pasteText, 1);
    l->addWidget(m_pasteCancel);
    l->addWidget(m_pasteAnyway);
    m_pasteBar->hide();
    const auto done = [this](bool paste) {
        const QString text = std::exchange(m_pending, {});
        m_pasteBar->hide();
        if (paste && m_live) m_view->paste(text);
        m_view->setFocus();
    };
    connect(m_pasteAnyway, &QPushButton::clicked, this, [done] { done(true); });
    connect(m_pasteCancel, &QPushButton::clicked, this, [done] { done(false); });
    return m_pasteBar;
}

fleet::BuiltCommand TerminalWindow::command(const fleet::SessionGrant &common, std::int64_t lastSerial)
{
    TerminalGrant g;
    static_cast<fleet::SessionGrant &>(g) = common;
    return fleet::CommandBuilder::buildTerminal(g, operatorEdit()->text().toStdString(), m_machine.toStdString(), base::Time::now(), lastSerial, waitBox()->value());
}

QString TerminalWindow::howToCompare(const QString &, const QString &fingerprint) const
{
    return tr("Run “updraftd desk-fingerprint --config FILE” on the machine itself: it must print %1.\n"
              "Do not go by what the fleet server or anyone on this connection says.").arg(fingerprint);
}

void TerminalWindow::connectTo(std::unique_ptr<sealed::Link> link, const fleet::SessionGrant &g, sealed::Handshake::KeyPair keys, const std::string &pinnedKey)
{
    m_shown = false;
    m_exitCode.reset();
    m_note->hide();
    m_view->reset();
    const QSize grid = m_view->grid();
    terminal::ViewerSession::Options o;
    o.session = g.session;
    o.machineId = m_machine.toStdString();
    o.keys = std::move(keys);
    o.pinnedKey = pinnedKey;
    o.cols = grid.width();
    o.rows = grid.height();
    const int turn = this->turn();
    terminal::ViewerSession::Events e;
    e.answered = [this, turn](const std::string &key, const std::string &code, bool known) {
        later(turn, [this, key, code, known] {
            onAnswered(key, code, known);
            if (!known) m_view->setText(tr("%1 answered. The shell starts once you have compared its key.").arg(m_name));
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
    {
        const std::lock_guard lock(m_outputLock);
        m_output.clear();
    }
    m_session = std::make_unique<terminal::ViewerSession>(std::move(link), std::move(o), std::move(e));
    m_session->start();
    m_who->clear();
    m_view->setText(tr("Waiting for %1.\n\nIt gets the request at its next report. An agent from before there were terminals does not answer it: update that one first.").arg(m_name));
    m_hint->setText(waitBox()->value() == 1 ? tr("The request is valid for one minute.") : tr("The request is valid for %1 minutes.").arg(waitBox()->value()));
    showLive(false);
}

void TerminalWindow::requested()
{
    if (!verifyBar()->isVisible()) m_view->setText(tr("%1 has the request and is connecting.").arg(m_name));
}

void TerminalWindow::accepted()
{
    m_view->setText(tr("Starting the shell on %1.").arg(m_name));
    m_session->confirm();
}

void TerminalWindow::onWelcome(const terminal::Messages::Welcome &w)
{
    m_poll.stop();
    m_ends = QDateTime::currentMSecsSinceEpoch() + std::int64_t(w.seconds) * 1000;
    const auto clean = [](const std::string &s) { return QString::fromStdString(fleet::SignerLabel::revealed(s)); };
    const QString shell = clean(w.shell);
    m_who->setText(tr("%1 on %2 · %3").arg(clean(w.account), m_name, shell.mid(std::max(shell.lastIndexOf(QLatin1Char('/')), shell.lastIndexOf(QLatin1Char('\\'))) + 1)));
    m_who->setToolTip(shell);
    m_view->setText({});
    m_shown = true;
    showLive(true);
    m_view->setFocus();
    showHint(m_view->capturing());
    showStats();
}

// The machine sends no more than this window has taken, so what waits here stays small.
void TerminalWindow::onOutput(const std::string &data)
{
    {
        const std::lock_guard lock(m_outputLock);
        const bool waiting = !m_output.empty();
        m_output += data;
        if (waiting) return;
    }
    QMetaObject::invokeMethod(this, [this] { showOutput(); }, Qt::QueuedConnection);
}

void TerminalWindow::showOutput()
{
    std::string data;
    {
        const std::lock_guard lock(m_outputLock);
        data = std::exchange(m_output, {});
    }
    if (data.empty() || !m_session) return;
    m_view->write(data);
    m_session->consumed(data.size());
}

void TerminalWindow::onTyped(const QByteArray &bytes)
{
    if (m_live && !m_session->input({bytes.constData(), std::size_t(bytes.size())})) m_hint->setText(tr("%1 is not taking any more input just now. The last of it was not sent.").arg(m_name));
}

// A line that is pasted runs at once, and what was copied may not be what was seen.
void TerminalWindow::onPaste(const QString &text)
{
    if (!m_live || text.isEmpty()) return;
    const auto lines = text.count(QLatin1Char('\n')) + text.count(QLatin1Char('\r')) - text.count(QStringLiteral("\r\n"));
    if (lines == 0) return m_view->paste(text);
    m_pending = text;
    QString first = text.trimmed();
    first.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n')).replace(QLatin1Char('\n'), QStringLiteral(" ⏎ "));
    if (first.size() > 160) first = first.left(160) + QStringLiteral("…");
    m_pasteText->setText((lines == 1 ? tr("This text has a line break, so it may run at once:") : tr("This text has %1 line breaks, so its lines may run at once:").arg(lines)) + QLatin1Char('\n') +
                         QString::fromStdString(fleet::SignerLabel::revealed(first.toStdString())));
    showTones();
    m_pasteBar->show();
    m_pasteCancel->setFocus();
}

void TerminalWindow::showHint(bool capturing)
{
    if (!m_live) return;
    m_hint->setText(capturing ? tr("Your keyboard goes to %1. Press %2 to get it back.").arg(m_name, DeskView::releaseKeys()) : tr("Click the terminal to type on %1.").arg(m_name));
}

void TerminalWindow::showStats()
{
    if (!m_session) return;
    const auto left = std::max<std::int64_t>(0, m_ends - QDateTime::currentMSecsSinceEpoch()) / 1000;
    const QString time = left >= 120 ? tr("%1 minutes left").arg(left / 60) : tr("%1 seconds left").arg(left);
    m_stats->setText(tr("%1 · %2 ms").arg(time).arg(m_session->roundTripMs(), 0, 'f', 0));
}

void TerminalWindow::showLive(bool live)
{
    m_live = live;
    m_view->setActive(live);
    m_paste->setEnabled(live);
    m_copy->setEnabled(live || m_shown);
    m_end->setVisible(live || m_session != nullptr);
    m_again->setVisible(!live && m_shown);
    if (live) return m_tick.start();
    m_tick.stop();
    m_stats->clear();
    m_pasteBar->hide();
    m_pending.clear();
}

void TerminalWindow::hangUp()
{
    if (m_session) m_session->end();   // onEnded follows
}

void TerminalWindow::drop()
{
    m_session.reset();
    showLive(false);
}

void TerminalWindow::showTones()
{
    m_note->setStyleSheet(ui_style::calloutStyle(m_exitCode && *m_exitCode == 0 ? Tone::Neutral : Tone::Warning, palette()));
    m_pasteBar->setStyleSheet(ui_style::calloutStyle(Tone::Warning, palette()));
}

void TerminalWindow::changeEvent(QEvent *e)
{
    SessionWindow::changeEvent(e);
    if (e->type() == QEvent::PaletteChange && m_pasteBar) showTones();
}

// What the terminal showed stays, with the reason above it, until the next one is asked for.
void TerminalWindow::fail(const QString &text)
{
    if (!m_shown) return SessionWindow::fail(text);
    startButton()->setEnabled(true);
    m_note->setText(text);
    showTones();
    m_note->show();
    m_hint->setText(tr("What it showed stays here until you close the window."));
}

} // namespace updraft::fleet_ui
