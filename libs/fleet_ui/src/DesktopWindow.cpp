#include "updraft/fleet_ui/DesktopWindow.h"

#include "updraft/base/Crypto.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/publish/SigningKey.h"
#include "updraft/fleet_ui/PushController.h"
#include "updraft/fleet_ui/PushPlanner.h"
#include "updraft/ui_style/Theme.h"

#include <QCloseEvent>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHash>
#include <QJsonArray>
#include <QMetaObject>
#include <QSplitter>
#include <QVBoxLayout>

namespace updraft::fleet_ui {

using fleet::DesktopGrant;
using ui_style::Tone;

std::string DeskPins::key(const QString &machine) const
{
    return base::Crypto::fromBase64(m_settings->value("desk/keys/" + machine).toString().toStdString(), 32).value_or("");
}

QString DeskPins::name(const QString &machine) const { return m_settings->value("desk/names/" + machine).toString(); }

void DeskPins::set(const QString &machine, const std::string &key, const QString &name)
{
    m_settings->setValue("desk/names/" + machine, name);
    m_settings->setValue("desk/keys/" + machine, QString::fromStdString(base::Crypto::toBase64(key)));
}

QString DeskPins::fingerprint(const std::string &key) { return QString::fromStdString(fleet::MachineKey::fingerprint(key)); }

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
    : QWidget(parent, Qt::Window), m_client(client), m_machine(machine), m_name(QString::fromStdString(fleet::SignerLabel::revealed(machineName.simplified().toStdString()))), m_settings(settings ? settings : &m_ownSettings),
      m_pins(m_settings), m_pages(new QStackedWidget)
{
    setWindowTitle(tr("%1 — Desktop").arg(m_name));
    setStyleSheet(ui_style::styleSheet(palette()));
    m_pages->addWidget(startPage());
    m_pages->addWidget(sessionPage());
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->addWidget(m_pages);
    resize(1120, 760);
    m_poll.setInterval(2000);
    connect(&m_poll, &QTimer::timeout, this, &DesktopWindow::pollCommand);
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &DesktopWindow::showStats);
}

DesktopWindow::~DesktopWindow()
{
    ++m_turn;
    m_session.reset();
}

QWidget *DesktopWindow::startPage()
{
    m_scope = new QComboBox;
    m_scope->addItems({tr("See the screen"), tr("See and control it")});
    m_scope->setAccessibleName(tr("What to ask for"));
    m_minutes = new QSpinBox;
    m_minutes->setRange(1, DesktopGrant::kMaxMinutes);
    m_minutes->setValue(30);
    m_minutes->setSuffix(tr(" minutes"));
    m_minutes->setAccessibleName(tr("Longest duration"));
    m_wait = new QSpinBox;
    m_wait->setRange(1, 24 * 60);
    m_wait->setValue(15);
    m_wait->setSuffix(tr(" minutes"));
    m_wait->setAccessibleName(tr("How long to wait for the machine"));
    m_operator = new QLineEdit(m_settings->value("desk/operator").toString());
    m_operator->setPlaceholderText(tr("Shown to the person at the machine"));
    m_operator->setMaxLength(80);
    m_operator->setAccessibleName(tr("Your name"));
    m_keyFile = new QLineEdit(m_settings->value("desk/keyfile").toString());
    m_keyFile->setPlaceholderText(tr("The publisher's signing key"));
    m_keyFile->setAccessibleName(tr("Signing key file"));
    auto *browse = new QPushButton(tr("Browse…"));
    browse->setAccessibleName(tr("Browse for the signing key"));
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString f = QFileDialog::getOpenFileName(this, tr("Signing key"));
        if (!f.isEmpty()) m_keyFile->setText(f);
    });
    m_start = new QPushButton(tr("Ask to connect"));
    m_start->setObjectName(QStringLiteral("primary"));
    m_start->setAccessibleName(tr("Ask to connect"));
    m_acceptKey = new QPushButton(tr("Connect and compare"));
    m_acceptKey->setAccessibleName(tr("Connect to the new key and compare it"));
    m_acceptKey->hide();
    m_problem = new QLabel;
    m_problem->setObjectName(QStringLiteral("callout"));
    m_problem->setMargin(10);
    m_problem->setWordWrap(true);
    m_problem->setTextFormat(Qt::PlainText);
    m_problem->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_problem->hide();

    auto *title = new QLabel(tr("Connect to %1").arg(m_name));
    title->setTextFormat(Qt::PlainText);
    QFont f = title->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * 1.3);
    title->setFont(f);
    auto *about = new QLabel(tr("The machine gets a signed request at its next report. Its owner must have turned screen sharing on, and the person there "
                                "is asked unless the owner said otherwise. They see a banner the whole time, and can end it."));
    about->setWordWrap(true);
    about->setProperty("muted", true);
    auto *key = new QHBoxLayout;
    key->addWidget(m_keyFile, 1);
    key->addWidget(browse);
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->addRow(tr("Ask to"), m_scope);
    form->addRow(tr("For at most"), m_minutes);
    form->addRow(tr("Wait for the machine for"), m_wait);
    form->addRow(tr("Your name"), m_operator);
    form->addRow(tr("Signing key"), key);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_start);
    buttons->addWidget(m_acceptKey);
    buttons->addStretch(1);

    auto *card = new QFrame;
    card->setObjectName(QStringLiteral("card"));
    card->setMaximumWidth(620);
    auto *cl = new QVBoxLayout(card);
    cl->setContentsMargins(24, 24, 24, 24);
    cl->setSpacing(14);
    cl->addWidget(title);
    cl->addWidget(about);
    cl->addLayout(form);
    cl->addWidget(m_problem);
    cl->addLayout(buttons);
    auto *page = new QWidget;
    auto *l = new QVBoxLayout(page);
    l->addStretch(1);
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    row->addWidget(card, 4);
    row->addStretch(1);
    l->addLayout(row);
    l->addStretch(2);
    connect(m_start, &QPushButton::clicked, this, &DesktopWindow::begin);
    connect(m_acceptKey, &QPushButton::clicked, this, [this] {
        m_compareNew = true;   // for one session, and nothing is saved before it is compared there
        begin();
    });
    return page;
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
        m_hint->setText(m_canControl && !m_verified ? tr("Compare the codes first: nothing you do here is sent yet.")
                        : !m_canControl ? tr("You see the screen. This session does not control it.")
                        : on ? tr("Your keyboard goes to %1. Press %2 to get it back.").arg(m_name, DeskView::releaseKeys())
                             : tr("Click the picture to type on %1.").arg(m_name));
    });
    connect(m_displays, &QComboBox::activated, this, [this](int i) { if (m_session) m_session->select(i); });
    connect(m_actual, &QCheckBox::toggled, this, [this](bool on) { m_view->setFit(!on); });
    connect(m_macros, &QPushButton::toggled, m_macroPanel, &QWidget::setVisible);
    connect(m_end, &QPushButton::clicked, this, &DesktopWindow::end);
    return page;
}

// Between the bar and the picture while nobody has checked that this is the machine.
QWidget *DesktopWindow::verifyPanel()
{
    m_verify = new QFrame;
    m_verify->setObjectName(QStringLiteral("callout"));
    m_verifyText = new QLabel;
    m_verifyText->setWordWrap(true);
    m_verifyText->setTextFormat(Qt::PlainText);
    m_verifyText->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_match = new QPushButton(tr("They match"));
    m_match->setAccessibleName(tr("The codes match: this is the machine"));
    m_differ = new QPushButton(tr("They differ"));
    m_differ->setAccessibleName(tr("The codes differ: end the session"));
    auto *l = new QHBoxLayout(m_verify);
    l->setContentsMargins(12, 10, 12, 10);
    l->setSpacing(12);
    l->addWidget(m_verifyText, 1);
    l->addWidget(m_differ);
    l->addWidget(m_match);
    m_verify->setStyleSheet(ui_style::calloutStyle(Tone::Warning, palette()));
    m_verify->hide();
    connect(m_match, &QPushButton::clicked, this, [this] { onCompared(true); });
    connect(m_differ, &QPushButton::clicked, this, [this] { onCompared(false); });
    return m_verify;
}

void DesktopWindow::onAnswered(const std::string &key, const std::string &code, bool known)
{
    m_answerKey = key;
    m_verified = known;
    const QString c = QString::fromStdString(code), shown = c.left(3) + QLatin1Char(' ') + c.mid(3);
    m_code->setText(tr("Code %1").arg(shown));
    m_verify->setVisible(!known);
    if (known) return;
    const std::string before = m_pins.key(m_machine);
    const QString title = before.empty()  ? tr("First connection: not verified.")
                          : before != key ? tr("Changed key: not verified.")
                                          : tr("This machine was called “%1” when you verified it.").arg(m_pins.name(m_machine));
    const QString old = before.empty() ? QString() : tr(" (before: %1)").arg(DeskPins::fingerprint(before));
    m_verifyText->setText(tr("%1 Something else could be posing as %2, so nothing you type is sent yet.\n"
                             "Ask the person there to read the code in the red banner: it must be %3.\n"
                             "Nobody there? Run “updraftd desk-fingerprint --config FILE” on the machine itself: it must print %4%5.")
                              .arg(title, m_name, shown, DeskPins::fingerprint(key), old));
}

// Only this makes a key the machine's: a relay can choose what answers, but not press the button.
void DesktopWindow::onCompared(bool same)
{
    if (!m_session || m_verified) return;
    if (!same) {
        end();
        return onEnded(QStringLiteral("codes-differ"));
    }
    m_verified = true;
    m_pins.set(m_machine, m_answerKey, m_name);
    m_session->confirm();
    m_verify->hide();
    if (!m_live) return;
    showLive(true);
    if (m_canControl) m_view->setFocus();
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

void DesktopWindow::say(const QString &text, Tone tone)
{
    m_tone = tone;
    m_problem->setText(text);
    m_problem->setStyleSheet(ui_style::calloutStyle(tone, palette()));
    m_problem->setVisible(!text.isEmpty());
}

void DesktopWindow::fail(const QString &text)
{
    say(text, Tone::Danger);
    m_start->setEnabled(true);
    m_pages->setCurrentIndex(0);
}

std::int64_t DesktopWindow::lastSerial() const
{
    const std::int64_t ceiling = m_keys.empty() ? INT64_MAX : fleet::CommandVerifier::highestAllowedSerial(base::Time::now());
    return fleet::CommandBuilder::highestSerial(QtJson::fromQt(m_client->commands()), ceiling);
}

// Why the machines would refuse this command from this key, going by the operators' keys file.
QString DesktopWindow::keyProblem(fleet::CommandAction action) const
{
    if (m_keys.empty()) return {};
    if (m_keys.needsCosign(action)) return tr("This needs two signatures. Push it with updraftctl fleet push --cosign, and let someone else approve it.");
    const auto key = publish::SigningKey::load(m_keyFile->text().trimmed().toStdString());
    if (!key.ok()) return QString::fromStdString(key.error);
    return QString::fromStdString(m_keys.signingProblem(action, fleet::KeyFingerprint::of(fleet::CommandSigner::publicKeyOf(key.key)), false));
}

void DesktopWindow::begin()
{
    m_problem->hide();
    m_acceptKey->hide();
    if (m_operator->text().trimmed().isEmpty()) return fail(tr("Give your name: the person at the machine sees who is asking."));
    m_settings->setValue("desk/operator", m_operator->text().trimmed());
    m_settings->setValue("desk/keyfile", m_keyFile->text().trimmed());
    m_start->setEnabled(false);
    m_client->request("GET", QStringLiteral("/admin/desk"), {}, [this, turn = ++m_turn](int status, const QJsonObject &o) {
        if (turn != m_turn) return;
        if (status != 200 && status != 404) return fail(tr("The fleet server cannot be reached."));
        if (!o.value(u"enabled").toBool()) return fail(tr("The fleet server does not relay desktops. Start it with --desk-port."));
        const QString url = o.value(u"url").toString();
        const QString own = QStringLiteral("%1://%2:%3").arg(o.value(u"scheme").toString(), m_client->server().host()).arg(o.value(u"port").toInt());
        askFor((url.isEmpty() ? own : url).toStdString());
    });
}

// A new session with keys of its own, asked for with a signed command.
void DesktopWindow::askFor(const std::string &relay)
{
    if (const QString why = keyProblem(fleet::CommandAction::Desktop); !why.isEmpty()) return fail(why);
    desk::Handshake::KeyPair keys = desk::Handshake::KeyPair::make();
    DesktopGrant g;
    g.session = DesktopGrant::newSession();
    g.scope = m_scope->currentIndex() == 1 ? DesktopGrant::Scope::Control : DesktopGrant::Scope::View;
    g.minutes = m_minutes->value();
    g.viewerKey = keys.publicKey;
    g.relay = relay;
    const auto built = fleet::CommandBuilder::buildDesktop(g, m_operator->text().toStdString(), m_machine.toStdString(), base::Time::now(), lastSerial(), m_wait->value());
    if (!built.command) return fail(QString::fromStdString(built.error));
    m_command = QString::fromStdString(built.command->id);
    PushController::send(m_client, *built.command, m_keyFile->text().trimmed(), [this, g, keys, turn = m_turn](bool ok, const QString &message) {
        if (turn != m_turn) return;
        if (!ok) return fail(message);
        const QByteArray body = QByteArray::fromStdString(base::Json().set("session", g.session).dump());
        m_client->request("POST", QStringLiteral("/admin/desk/ticket"), body, [this, g, keys, turn](int status, const QJsonObject &o) {
            if (turn != m_turn) return;
            const QString ticket = o.value(u"ticket").toString();
            if (status != 200 || ticket.isEmpty()) return fail(tr("The fleet server gave no access to its relay. It may need an update."));
            connectTo(g, keys, ticket.toStdString());
        });
    });
}

void DesktopWindow::later(int turn, std::function<void()> f)
{
    QMetaObject::invokeMethod(this, [this, turn, f = std::move(f)] { if (turn == m_turn) f(); }, Qt::QueuedConnection);
}

void DesktopWindow::connectTo(const DesktopGrant &g, desk::Handshake::KeyPair keys, const std::string &ticket)
{
    desk_net::RelayLink::Options l;
    l.url = g.relay;
    l.session = g.session;
    l.role = desk_net::RelayLink::Role::Viewer;
    l.ticket = ticket;
    desk::ViewerSession::Options o;
    o.session = g.session;
    o.machineId = m_machine.toStdString();
    o.keys = std::move(keys);
    // The name comes from the fleet server: a machine shown under another name than it was compared as is compared again.
    if (!std::exchange(m_compareNew, false) && m_pins.name(m_machine) == m_name) o.pinnedKey = m_pins.key(m_machine);
    const int turn = m_turn;
    desk::ViewerSession::Events e;
    e.answered = [this, turn](const std::string &key, const std::string &code, bool known) {
        later(turn, [this, key, code, known] { onAnswered(key, code, known); });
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
    m_canControl = g.scope == DesktopGrant::Scope::Control;
    m_verified = false;
    m_verify->hide();
    m_session = std::make_unique<desk::ViewerSession>(std::make_unique<desk_net::RelayLink>(std::move(l)), std::move(o), std::move(e));
    m_session->start();
    m_code->clear();
    m_stats->clear();
    m_displays->clear();
    m_macroNote->clear();
    showLive(false);
    m_view->setText(tr("Waiting for %1.\n\nIt gets the request at its next report, and then the person there is asked.").arg(m_name));
    m_hint->setText(tr("The request is valid for %1.").arg(m_wait->value() == 1 ? tr("one minute") : tr("%1 minutes").arg(m_wait->value())));
    m_pages->setCurrentIndex(1);
    m_poll.start();
}

void DesktopWindow::showLive(bool live)
{
    m_live = live;
    m_displays->setEnabled(live);
    m_actual->setEnabled(live);
    const bool act = live && m_canControl && m_verified;
    m_record->setEnabled(act);
    m_play->setEnabled(act && m_macrosAllowed);
    m_view->setControl(act);
    if (live) m_tick.start();
    else m_tick.stop();
}

// Until the machine appears, its answer to the command may already say that it will not.
void DesktopWindow::pollCommand()
{
    if (m_live || !m_session) return m_poll.stop();
    m_client->poll(QStringLiteral("/admin/commands/%1/machines").arg(m_command), [this, turn = m_turn](int status, const QJsonObject &o) {
        if (turn != m_turn || m_live || status != 200) return;
        const QJsonObject r = o.value(u"machines").toArray().at(0).toObject();
        const QString outcome = r.value(u"outcome").toString(), code = r.value(u"code").toString();
        if (outcome == u"applied" && code == u"started") m_view->setText(tr("%1 has the request. Waiting for the person there to allow it.").arg(m_name));
        else if (!outcome.isEmpty()) onEnded(code);
    });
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
    if (first && m_canControl && m_verified) m_view->setFocus();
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

void DesktopWindow::onEnded(const QString &reason)
{
    ++m_turn;
    m_poll.stop();
    if (reason == u"key-changed" && m_session) m_newKey = m_session->changedKey();
    if (m_recorder) record();
    m_session.reset();
    m_playing = false;
    m_play->setText(tr("Play"));
    showLive(false);
    if (reason != u"key-changed") return fail(reasonText(reason));
    fail(tr("%1 answered with another key than before. That happens when the machine or its agent was set up anew, and also when something poses as it. "
            "Nothing was sent to it.\n\nKnown key: %2\nNew key: %3\n\nConnect only if you know why it changed. You compare the codes then, before the new key replaces the known one.")
             .arg(m_name, DeskPins::fingerprint(m_pins.key(m_machine)), DeskPins::fingerprint(m_newKey)));
    m_acceptKey->setVisible(!m_newKey.empty());
}

void DesktopWindow::end()
{
    if (m_session) m_session->end();   // onEnded follows
}

void DesktopWindow::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() != QEvent::PaletteChange) return;
    setStyleSheet(ui_style::styleSheet(palette()));
    m_problem->setStyleSheet(ui_style::calloutStyle(m_tone, palette()));
    m_verify->setStyleSheet(ui_style::calloutStyle(Tone::Warning, palette()));
}

void DesktopWindow::closeEvent(QCloseEvent *e)
{
    ++m_turn;
    m_poll.stop();
    m_session.reset();
    showLive(false);
    m_start->setEnabled(true);
    m_pages->setCurrentIndex(0);
    QWidget::closeEvent(e);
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
    const auto built = fleet::CommandBuilder::buildMacro(*m, m_operator->text().toStdString(), target, base::Time::now(), lastSerial(), m_wait->value());
    if (!built.command) return m_macroNote->setText(QString::fromStdString(built.error));
    PushController::send(m_client, *built.command, m_keyFile->text().trimmed(), [this](bool, const QString &message) { m_macroNote->setText(message); });
}

} // namespace updraft::fleet_ui
