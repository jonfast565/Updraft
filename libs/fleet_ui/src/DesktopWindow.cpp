#include "updraft/fleet_ui/DesktopWindow.h"

#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet_ui/PushController.h"
#include "updraft/fleet_ui/PushPlanner.h"
#include "updraft/ui_style/Theme.h"

#include <QFontDatabase>
#include <QHBoxLayout>
#include <QHash>
#include <QJsonArray>
#include <QMetaObject>
#include <QSplitter>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

using fleet::DesktopGrant;
using ui_style::Tone;

namespace {
QString spaced(const QString &code) { return code.left(3) + QLatin1Char(' ') + code.mid(3); }
} // namespace

QString DesktopWindow::reasonText(const QString &code)
{
    static const QHash<QString, QString> words{
        {"desktop-off", tr("The machine's owner has not turned screen sharing on (desktop.enabled in its agent's settings).")},
        {"control-off", tr("The machine's owner allows seeing its screen, but not controlling it (desktop.control).")},
        {"macros-off", tr("The machine's owner does not allow macros (desktop.macros).")},
        {"relay-host", tr("The machine only uses a relay on its own fleet server's address.")},
        {"busy", tr("The machine is already sharing its screen or playing a macro.")},
        {"no-tray", tr("The Updraft app is not running in front of a user there.")},
        {"no-user", tr("Nobody is logged in at the machine's screen.")},
        {"locked", tr("The machine's screen is locked.")},
        {"session-unknown", tr("The machine cannot tell whether its screen is locked, so it does not share it.")},
        {"view-unsupported", tr("The machine's desktop does not support screen sharing.")},
        {"control-unsupported", tr("The machine's desktop does not support being controlled. Try to only see its screen.")},
        {"denied", tr("The person at the machine said no.")},
        {"no-answer", tr("Nobody at the machine answered.")},
        {"tray-gone", tr("The Updraft app went away on the machine.")},
        {"ended-here", tr("The person at the machine ended it.")},
        {"ended-by-viewer", tr("You ended the session.")},
        {"expired", tr("The time allowed for the session is up.")},
        {"no-permission", tr("The machine's system did not allow it. On a Mac, Updraft must be allowed in Privacy & Security there.")},
        {"portal-closed", tr("The machine's desktop ended the sharing.")},
        {"capture", tr("The machine's screen could not be captured.")},
        {"disconnected", tr("The connection was lost.")},
        {"timeout", tr("The machine stopped answering.")},
        {"unreachable", tr("The desktop relay cannot be reached.")},
        {"tls", tr("The desktop relay's certificate is not trusted.")},
        {"refused", tr("The desktop relay does not know this session any more.")},
        {"taken", tr("Someone else is already in this session.")},
        {"tampered", tr("The connection was tampered with on its way, so it was ended.")},
        {"protocol", tr("The other side sent something this console does not understand.")},
        {"not-the-machine", tr("What answered is not this machine: its signature is wrong. Nothing was sent to it.")},
        {"codes-differ", tr("The codes differ, so what answered was not this machine. Nothing you typed was sent to it. Someone may be between this console and the machine: check the fleet server.")},
        {"interrupted", tr("The person at the machine used the mouse or keyboard.")},
        {"input", tr("The machine's system refused the input.")},
        {"unsupported", tr("The two sides have no video format in common.")}};
    return words.value(code, code.isEmpty() ? tr("The session ended.") : tr("The session ended (%1).").arg(code));
}

DesktopWindow::DesktopWindow(QtFleetClient *client, const QString &machine, const QString &machineName, QSettings *settings, QWidget *parent)
    : SessionWindow(fleet::CommandAction::Desktop, client, machine, machineName, settings, parent)
{
    setWindowTitle(tr("%1 — Desktop").arg(m_name));
    m_scope = new QComboBox;
    m_scope->addItems({tr("See the screen"), tr("See and control it")});
    m_scope->setAccessibleName(tr("What to ask for"));
    const Words words{tr("Connect to %1").arg(m_name),
                      tr("The machine gets a signed request at its next report. Its owner must have turned screen sharing on, and the person there "
                         "is asked unless the owner said otherwise. They see a banner the whole time, and can end it."),
                      tr("Ask to connect"), tr("Shown to the person at the machine"), tr("Give your name: the person at the machine sees who is asking.")};
    addPages(startPage(words, m_scope), sessionPage());
    resize(1120, 760);
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &DesktopWindow::showStats);
}

DesktopWindow::~DesktopWindow()
{
    newTurn();
    m_view->disconnect(this);   // it goes later than this, and says that it loses the keyboard
    m_session.reset();
}

QWidget *DesktopWindow::sessionPage()
{
    m_view = new DeskView;
    m_scroll = new QScrollArea;
    m_scroll->setWidget(m_view);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    m_scroll->setFocusPolicy(Qt::NoFocus);
    m_code = new QLabel;
    m_code->setAccessibleName(tr("Session code"));
    m_code->setToolTip(tr("The banner on the machine shows the same code. If the person there reads you another one, end the session."));
    m_stats = new QLabel;
    m_stats->setAccessibleName(tr("Frame rate and round trip"));
    m_stats->setProperty("muted", true);
    m_hint = new QLabel;
    m_hint->setAccessibleName(tr("Where the keyboard goes"));
    m_hint->setProperty("muted", true);
    m_displays = new QComboBox;
    m_displays->setAccessibleName(tr("Display"));
    m_displays->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_actual = new QCheckBox(tr("Actual size"));
    m_actual->setAccessibleName(tr("Actual size"));
    m_macros = new QPushButton(tr("Macros"));
    m_macros->setCheckable(true);
    m_macros->setAccessibleName(tr("Show macros"));
    m_end = new QPushButton(tr("End"));
    m_end->setAccessibleName(tr("End the session"));

    auto *bar = new QHBoxLayout;
    bar->setContentsMargins(12, 8, 12, 8);
    bar->setSpacing(12);
    bar->addWidget(m_displays);
    bar->addWidget(m_actual);
    bar->addWidget(m_code);
    bar->addWidget(m_stats);
    bar->addStretch(1);
    bar->addWidget(m_macros);
    bar->addWidget(m_end);
    auto *split = new QSplitter;
    split->addWidget(m_scroll);
    split->addWidget(macroPanel());
    split->setStretchFactor(0, 1);
    split->setChildrenCollapsible(false);
    split->setSizes({800, 320});
    auto *foot = new QHBoxLayout;
    foot->setContentsMargins(12, 6, 12, 8);
    foot->addWidget(m_hint, 1);
    auto *page = new QWidget;
    auto *l = new QVBoxLayout(page);
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(0);
    l->addLayout(bar);
    l->addWidget(verifyPanel());
    l->addWidget(split, 1);
    l->addLayout(foot);

    connect(m_view, &DeskView::input, this, &DesktopWindow::input);
    connect(m_view, &DeskView::capturingChanged, this, [this](bool on) {
        m_hint->setText(m_canControl && !verified() ? tr("Compare the codes first: nothing you do here is sent yet.")
                        : !m_canControl ? tr("You see the screen. This session does not control it.")
                        : on ? tr("Your keyboard goes to %1. Press %2 to get it back.").arg(m_name, DeskView::releaseKeys())
                             : tr("Click the picture to type on %1.").arg(m_name));
    });
    connect(m_displays, &QComboBox::activated, this, [this](int i) { if (m_session) m_session->select(i); });
    connect(m_actual, &QCheckBox::toggled, this, [this](bool on) { m_view->setFit(!on); });
    connect(m_macros, &QPushButton::toggled, m_macroPanel, &QWidget::setVisible);
    connect(m_end, &QPushButton::clicked, this, &DesktopWindow::hangUp);
    return page;
}

QWidget *DesktopWindow::macroPanel()
{
    m_macroPanel = new QFrame;
    m_macroPanel->setObjectName(QStringLiteral("card"));
    m_macroPanel->setMinimumWidth(280);
    m_macroText = new QPlainTextEdit;
    m_macroText->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_macroText->setLineWrapMode(QPlainTextEdit::NoWrap);
    m_macroText->setAccessibleName(tr("Macro"));
    m_macroText->setPlaceholderText(QStringLiteral("{\"name\": \"…\", \"steps\": [\n  {\"key\": \"ctrl+s\"}\n]}"));
    m_record = new QPushButton(tr("Record"));
    m_record->setAccessibleName(tr("Record what I do"));
    m_check = new QPushButton(tr("Check"));
    m_check->setAccessibleName(tr("Check the macro"));
    m_play = new QPushButton(tr("Play"));
    m_play->setAccessibleName(tr("Play the macro in this session"));
    m_push = new QPushButton(tr("Push"));
    m_push->setAccessibleName(tr("Send the macro to this machine as a signed command"));
    m_push->setToolTip(tr("Sends it as a signed command, to run without a session."));
    m_macroNote = new QLabel;
    m_macroNote->setWordWrap(true);
    m_macroNote->setTextFormat(Qt::PlainText);
    m_macroNote->setProperty("muted", true);
    auto *title = new QLabel(tr("Macro"));
    QFont f = title->font();
    f.setBold(true);
    title->setFont(f);
    auto *buttons = new QHBoxLayout;
    for (QPushButton *b : {m_record, m_check, m_play, m_push}) buttons->addWidget(b);
    auto *l = new QVBoxLayout(m_macroPanel);
    l->addWidget(title);
    l->addWidget(m_macroText, 1);
    l->addWidget(m_macroNote);
    l->addLayout(buttons);
    m_macroPanel->hide();
    connect(m_record, &QPushButton::clicked, this, &DesktopWindow::record);
    connect(m_check, &QPushButton::clicked, this, [this] {
        if (const auto m = macro()) m_macroNote->setText(tr("Valid: %1, %2 seconds.").arg(m->steps.size() == 1 ? tr("one step") : tr("%1 steps").arg(m->steps.size())).arg(double(m->durationMs()) / 1000, 0, 'f', 1));
    });
    connect(m_play, &QPushButton::clicked, this, [this] {
        if (m_playing) return m_session->stopMacro();
        if (const auto m = macro(); m && m_session) m_session->playMacro(fleet::Macro::toJson(*m).dump());
    });
    connect(m_push, &QPushButton::clicked, this, &DesktopWindow::pushMacro);
    return m_macroPanel;
}

fleet::BuiltCommand DesktopWindow::command(const fleet::SessionGrant &common, std::int64_t lastSerial)
{
    DesktopGrant g;
    static_cast<fleet::SessionGrant &>(g) = common;
    g.scope = m_scope->currentIndex() == 1 ? DesktopGrant::Scope::Control : DesktopGrant::Scope::View;
    m_canControl = g.scope == DesktopGrant::Scope::Control;
    return fleet::CommandBuilder::buildDesktop(g, operatorEdit()->text().toStdString(), m_machine.toStdString(), base::Time::now(), lastSerial, waitBox()->value());
}

QString DesktopWindow::howToCompare(const QString &code, const QString &fingerprint) const
{
    return tr("Ask the person there to read the code in the red banner: it must be %1.\n"
              "Nobody there? Run “updraftd desk-fingerprint --config FILE” on the machine itself: it must print %2.")
        .arg(spaced(code), fingerprint);
}

void DesktopWindow::accepted()
{
    m_session->confirm();
    if (!m_live) return;
    showLive(true);
    if (m_canControl) m_view->setFocus();
}

void DesktopWindow::requested() { m_view->setText(tr("%1 has the request. Waiting for the person there to allow it.").arg(m_name)); }

void DesktopWindow::hangUp()
{
    if (m_session) m_session->end();   // onEnded follows
}

void DesktopWindow::drop()
{
    if (m_recorder) record();
    m_session.reset();
    m_playing = false;
    m_play->setText(tr("Play"));
    showLive(false);
}

void DesktopWindow::connectTo(std::unique_ptr<sealed::Link> link, const fleet::SessionGrant &g, sealed::Handshake::KeyPair keys, const std::string &pinnedKey)
{
    desk::ViewerSession::Options o;
    o.session = g.session;
    o.machineId = m_machine.toStdString();
    o.keys = std::move(keys);
    o.pinnedKey = pinnedKey;
    const int turn = this->turn();
    desk::ViewerSession::Events e;
    e.answered = [this, turn](const std::string &key, const std::string &code, bool known) {
        later(turn, [this, key, code, known] {
            m_code->setText(tr("Code %1").arg(spaced(QString::fromStdString(code))));
            onAnswered(key, code, known);
        });
    };
    e.welcome = [this, turn](const desk::Messages::Welcome &w) { later(turn, [this, w] { onWelcome(w); }); };
    e.picture = [this](const desk::ViewerSession::Shown &s) { onPicture(s); };
    e.notice = [this, turn](const std::string &code) {
        later(turn, [this, code] {
            m_macroNote->setText(code == "macro-invalid" ? tr("The machine did not accept this macro.") : code == "macro-busy" ? tr("A macro is already playing.")
                                 : code == "input-refused" ? tr("The machine's system refused the input.") : reasonText(QString::fromStdString(code)));
        });
    };
    e.macro = [this, turn](const desk::Messages::MacroState &m) { later(turn, [this, m] { onMacro(m); }); };
    e.ended = [this, turn](const std::string &reason) { later(turn, [this, reason] { onEnded(QString::fromStdString(reason)); }); };
    m_session = std::make_unique<desk::ViewerSession>(std::move(link), std::move(o), std::move(e));
    m_session->start();
    m_code->clear();
    m_stats->clear();
    m_displays->clear();
    m_macroNote->clear();
    showLive(false);
    m_view->setText(tr("Waiting for %1.\n\nIt gets the request at its next report, and then the person there is asked.").arg(m_name));
    m_hint->setText(tr("The request is valid for %1.").arg(waitBox()->value() == 1 ? tr("one minute") : tr("%1 minutes").arg(waitBox()->value())));
}

void DesktopWindow::showLive(bool live)
{
    m_live = live;
    m_displays->setEnabled(live);
    m_actual->setEnabled(live);
    const bool act = live && m_canControl && verified();
    m_record->setEnabled(act);
    m_play->setEnabled(act && m_macrosAllowed);
    m_view->setControl(act);
    if (live) m_tick.start();
    else m_tick.stop();
}

void DesktopWindow::onWelcome(const desk::Messages::Welcome &w)
{
    m_poll.stop();
    m_canControl = w.scope == DesktopGrant::Scope::Control;
    m_macrosAllowed = w.macros;
    {
        const QSignalBlocker quiet(m_displays);
        m_displays->clear();
        for (const desk::Display &d : w.displays)
            m_displays->addItem(d.width > 0 ? tr("%1 (%2 × %3)").arg(QString::fromStdString(d.name)).arg(d.width).arg(d.height) : QString::fromStdString(d.name));
        m_displays->setCurrentIndex(w.display);
    }
    m_view->setDisplay(w.display);
    const bool first = !m_live;
    showLive(true);
    m_play->setToolTip(w.macros ? QString() : reasonText(QStringLiteral("macros-off")));
    if (first && m_canControl && verified()) m_view->setFocus();
    emit m_view->capturingChanged(m_view->capturing());   // the line below the picture
}

// The newest picture waits for this window's thread; one that is replaced before was never worth drawing.
void DesktopWindow::onPicture(const desk::ViewerSession::Shown &s)
{
    {
        const std::lock_guard lock(m_pictureLock);
        const bool waiting = m_newest != nullptr;
        m_newest = s.image;
        m_codec = s.codec;
        if (waiting) return;
    }
    QMetaObject::invokeMethod(this, [this] {
        desk::ImagePtr image;
        {
            const std::lock_guard lock(m_pictureLock);
            image = std::exchange(m_newest, nullptr);
        }
        if (image && image->pixels() && m_session) m_view->setPicture(image);
    }, Qt::QueuedConnection);
}

void DesktopWindow::showStats()
{
    if (!m_session) return;
    const auto s = m_session->stats();
    m_stats->setText(tr("%1 fps · %2 ms · %3").arg(s.fps, 0, 'f', 0).arg(s.roundTripMs, 0, 'f', 0).arg(QString::fromStdString(desk::Codecs::name(m_codec))));
}

// ---------- input and macros ----------

void DesktopWindow::input(const desk::InputEvent &e)
{
    if (!m_session) return;
    m_session->send(e);
    if (!m_recorder) return;
    m_recorder->add(e, desk::Clock::now());
    if (m_recorder->full()) record();
}

void DesktopWindow::record()
{
    if (!m_recorder) {
        m_recorder.emplace(std::max(0, m_displays->currentIndex()));
        m_record->setText(tr("Stop"));
        m_macroNote->setText(tr("Recording. What you do on the picture becomes the macro."));
        m_view->setFocus();
        return;
    }
    const auto m = m_recorder->finish(tr("Recorded %1").arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd hh:mm"))).toStdString());
    m_recorder.reset();
    m_record->setText(tr("Record"));
    if (!m) return m_macroNote->setText(tr("Nothing was recorded."));
    m_macroText->setPlainText(QString::fromStdString(fleet::Macro::pretty(*m)));
    m_macroNote->setText(tr("Recorded %1. What you typed is in it as keys: do not keep passwords in a macro.").arg(m->steps.size() == 1 ? tr("one step") : tr("%1 steps").arg(m->steps.size())));
}

std::optional<fleet::Macro> DesktopWindow::macro()
{
    std::string why;
    auto m = fleet::Macro::parse(m_macroText->toPlainText().toStdString(), &why);
    if (!m) m_macroNote->setText(tr("Not valid: %1.").arg(QString::fromStdString(why)));
    return m;
}

void DesktopWindow::onMacro(const desk::Messages::MacroState &s)
{
    m_playing = s.running;
    m_play->setText(s.running ? tr("Stop") : tr("Play"));
    if (s.paused) return m_macroNote->setText(tr("Paused at step %1 of %2: the person there used the mouse or keyboard.").arg(s.steps + 1).arg(s.of));
    if (s.running) return m_macroNote->setText(tr("Playing…"));
    const QString how = s.reason == "done" ? tr("It finished.") : reasonText(QString::fromStdString(s.reason));
    m_macroNote->setText(tr("%1 of %2 steps. %3").arg(s.steps).arg(s.of).arg(how));
}

void DesktopWindow::pushMacro()
{
    const auto m = macro();
    if (!m) return;
    if (const QString why = keyProblem(fleet::CommandAction::Macro); !why.isEmpty()) return m_macroNote->setText(why);
    PushTarget target;
    target.machines = {m_machine.toStdString()};
    const auto built = fleet::CommandBuilder::buildMacro(*m, operatorEdit()->text().toStdString(), target, base::Time::now(), lastSerial(), waitBox()->value());
    if (!built.command) return m_macroNote->setText(QString::fromStdString(built.error));
    PushController::send(m_client, *built.command, keyEdit()->text().trimmed(), [this](bool, const QString &message) { m_macroNote->setText(message); });
}

} // namespace updraft::fleet_ui
