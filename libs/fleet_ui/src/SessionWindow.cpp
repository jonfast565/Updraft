#include "updraft/fleet_ui/SessionWindow.h"

#include "updraft/base/Crypto.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet_ui/PushController.h"
#include "updraft/fleet_ui/PushPlanner.h"
#include "updraft/publish/SigningKey.h"

#include <QCloseEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QMetaObject>
#include <QVBoxLayout>

#include <utility>

namespace updraft::fleet_ui {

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

SessionWindow::SessionWindow(fleet::CommandAction action, QtFleetClient *client, const QString &machine, const QString &machineName, QSettings *settings, QWidget *parent)
    : QWidget(parent, Qt::Window), m_client(client), m_machine(machine), m_name(QString::fromStdString(fleet::SignerLabel::revealed(machineName.simplified().toStdString()))),
      m_action(action), m_settings(settings ? settings : &m_ownSettings), m_pins(m_settings), m_poll(client), m_pages(new QStackedWidget)
{
    setStyleSheet(ui_style::styleSheet(palette()));
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->addWidget(m_pages);
    m_poll.setInterval(2000);
    connect(&m_poll, &LiveTimer::timeout, this, &SessionWindow::pollCommand);
}

void SessionWindow::addPages(QWidget *start, QWidget *session)
{
    m_pages->addWidget(start);
    m_pages->addWidget(session);
}

QString SessionWindow::whenTold() const
{
    for (const QJsonValue &m : m_client->machines())
        if (m[u"id"].toString() == m_machine && !m[u"live"].toString().isEmpty()) return tr("It has a line to the server open, so it gets the request at once.");
    return tr("It gets the request at its next report.");
}

void SessionWindow::showSession() { m_pages->setCurrentIndex(1); }

QWidget *SessionWindow::startPage(const Words &words, QWidget *what)
{
    m_words = words;
    m_minutes = new QSpinBox;
    m_minutes->setRange(1, fleet::SessionGrant::kMaxMinutes);
    m_minutes->setValue(30);
    m_minutes->setSuffix(tr(" minutes"));
    m_minutes->setAccessibleName(tr("Longest duration"));
    m_wait = new QSpinBox;
    m_wait->setRange(1, 24 * 60);
    m_wait->setValue(15);
    m_wait->setSuffix(tr(" minutes"));
    m_wait->setAccessibleName(tr("How long to wait for the machine"));
    m_operator = new QLineEdit(m_settings->value("desk/operator").toString());
    m_operator->setPlaceholderText(words.operatorHint);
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
    m_start = new QPushButton(words.start);
    m_start->setObjectName(QStringLiteral("primary"));
    m_start->setAccessibleName(words.start);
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

    auto *title = new QLabel(words.title);
    title->setTextFormat(Qt::PlainText);
    QFont f = title->font();
    f.setBold(true);
    f.setPointSizeF(f.pointSizeF() * 1.3);
    title->setFont(f);
    auto *about = new QLabel(words.about);
    about->setWordWrap(true);
    about->setProperty("muted", true);
    auto *key = new QHBoxLayout;
    key->addWidget(m_keyFile, 1);
    key->addWidget(browse);
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    if (what) form->addRow(tr("Ask to"), what);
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
    connect(m_start, &QPushButton::clicked, this, &SessionWindow::begin);
    connect(m_acceptKey, &QPushButton::clicked, this, [this] {
        m_compareNew = true;   // for one session, and nothing is saved before it is compared there
        begin();
    });
    return page;
}

// Between the bar and what the session shows while nobody has checked that this is the machine.
QWidget *SessionWindow::verifyPanel()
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

void SessionWindow::onAnswered(const std::string &key, const std::string &code, bool known)
{
    m_answerKey = key;
    m_verified = known;
    m_verify->setVisible(!known);
    if (known) return;
    const std::string before = m_pins.key(m_machine);
    const QString title = before.empty()  ? tr("First connection: not verified.")
                          : before != key ? tr("Changed key: not verified.")
                                          : tr("This machine was called “%1” when you verified it.").arg(m_pins.name(m_machine));
    const QString old = before.empty() ? QString() : tr(" (before: %1)").arg(DeskPins::fingerprint(before));
    m_verifyText->setText(tr("%1 Something else could be posing as %2, so nothing you type is sent yet.").arg(title, m_name) + QLatin1Char('\n') +
                          howToCompare(QString::fromStdString(code), DeskPins::fingerprint(key) + old));
}

// Only this makes a key the machine's: a relay can choose what answers, but not press the button.
void SessionWindow::onCompared(bool same)
{
    if (!connected() || m_verified) return;
    if (!same) {
        hangUp();
        return onEnded(QStringLiteral("codes-differ"));
    }
    m_verified = true;
    m_pins.set(m_machine, m_answerKey, m_name);
    m_verify->hide();
    accepted();
}

void SessionWindow::say(const QString &text, Tone tone)
{
    m_tone = tone;
    m_problem->setText(text);
    m_problem->setStyleSheet(ui_style::calloutStyle(tone, palette()));
    m_problem->setVisible(!text.isEmpty());
}

void SessionWindow::fail(const QString &text)
{
    say(text, Tone::Danger);
    m_start->setEnabled(true);
    m_pages->setCurrentIndex(0);
}

std::int64_t SessionWindow::lastSerial() const
{
    const std::int64_t ceiling = m_keys.empty() ? INT64_MAX : fleet::CommandVerifier::highestAllowedSerial(base::Time::now());
    return fleet::CommandBuilder::highestSerial(QtJson::fromQt(m_client->commands()), ceiling);
}

// Why the machines would refuse this command from this key, going by the operators' keys file.
QString SessionWindow::keyProblem(fleet::CommandAction action) const
{
    if (m_keys.empty()) return {};
    if (m_keys.needsCosign(action)) return tr("This needs two signatures. Push it with updraftctl fleet push --cosign, and let someone else approve it.");
    const auto key = publish::SigningKey::load(m_keyFile->text().trimmed().toStdString());
    if (!key.ok()) return QString::fromStdString(key.error);
    return QString::fromStdString(m_keys.signingProblem(action, fleet::KeyFingerprint::of(fleet::CommandSigner::publicKeyOf(key.key)), false));
}

void SessionWindow::begin()
{
    m_problem->hide();
    m_acceptKey->hide();
    if (m_operator->text().trimmed().isEmpty()) return fail(m_words.needsName);
    m_settings->setValue("desk/operator", m_operator->text().trimmed());
    m_settings->setValue("desk/keyfile", m_keyFile->text().trimmed());
    m_start->setEnabled(false);
    m_client->request("GET", QStringLiteral("/admin/desk"), {}, [this, turn = ++m_turn](int status, const QJsonObject &o) {
        if (turn != m_turn) return;
        if (status != 200 && status != 404) return fail(tr("The fleet server cannot be reached."));
        if (!o.value(u"enabled").toBool()) return fail(tr("The fleet server does not relay sessions. Start it with --desk."));
        const QString url = o.value(u"url").toString();
        const QString own = QStringLiteral("%1://%2:%3").arg(o.value(u"scheme").toString(), m_client->server().host()).arg(o.value(u"port").toInt());
        askFor((url.isEmpty() ? own : url).toStdString());
    });
}

// A new session with keys of its own, asked for with a signed command.
void SessionWindow::askFor(const std::string &relay)
{
    if (const QString why = keyProblem(m_action); !why.isEmpty()) return fail(why);
    const sealed::Handshake::KeyPair keys = sealed::Handshake::KeyPair::make();
    fleet::SessionGrant g;
    g.session = fleet::SessionGrant::newSession();
    g.minutes = m_minutes->value();
    g.viewerKey = keys.publicKey;
    g.relay = relay;
    const auto built = command(g, lastSerial());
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
            join(g, keys, ticket.toStdString());
        });
    });
}

void SessionWindow::join(const fleet::SessionGrant &g, sealed::Handshake::KeyPair keys, const std::string &ticket)
{
    using desk_net::RelayLink;
    // The name comes from the fleet server: a machine shown under another name than it was compared as is compared again.
    const bool compare = std::exchange(m_compareNew, false) || m_pins.name(m_machine) != m_name;
    m_verified = false;
    m_verify->hide();
    connectTo(std::make_unique<RelayLink>(RelayLink::Options{g.relay, g.session, RelayLink::Role::Viewer, ticket, {}}), g, std::move(keys), compare ? std::string() : m_pins.key(m_machine));
    m_pages->setCurrentIndex(1);
    m_poll.setTopics({QStringLiteral("command:") + m_command});
    m_poll.start();
}

void SessionWindow::later(int turn, std::function<void()> f)
{
    QMetaObject::invokeMethod(this, [this, turn, f = std::move(f)] { if (turn == m_turn) f(); }, Qt::QueuedConnection);
}

// Until the machine appears, its answer to the command may already say that it will not.
void SessionWindow::pollCommand()
{
    if (live() || !connected()) return m_poll.stop();
    m_client->poll(QStringLiteral("/admin/commands/%1/machines").arg(m_command), [this, turn = m_turn](int status, const QJsonObject &o) {
        if (turn != m_turn || live() || status != 200) return;
        const QJsonObject r = o.value(u"machines").toArray().at(0).toObject();
        const QString outcome = r.value(u"outcome").toString(), code = r.value(u"code").toString();
        if (outcome == u"applied" && code == u"started") requested();
        else if (!outcome.isEmpty()) onEnded(code);
    });
}

void SessionWindow::onEnded(const QString &reason)
{
    newTurn();
    m_poll.stop();
    if (reason == u"key-changed") m_newKey = changedKey();
    drop();
    m_verify->hide();
    if (reason != u"key-changed") return fail(this->reason(reason));
    fail(tr("%1 answered with another key than before. That happens when the machine or its agent was set up anew, and also when something poses as it. "
            "Nothing was sent to it.\n\nKnown key: %2\nNew key: %3\n\nConnect only if you know why it changed. You compare the keys then, before the new one replaces the known one.")
             .arg(m_name, DeskPins::fingerprint(m_pins.key(m_machine)), DeskPins::fingerprint(m_newKey)));
    m_acceptKey->setVisible(!m_newKey.empty());
}

void SessionWindow::changeEvent(QEvent *e)
{
    QWidget::changeEvent(e);
    if (e->type() != QEvent::PaletteChange || !m_problem || !m_verify) return;
    setStyleSheet(ui_style::styleSheet(palette()));
    m_problem->setStyleSheet(ui_style::calloutStyle(m_tone, palette()));
    m_verify->setStyleSheet(ui_style::calloutStyle(Tone::Warning, palette()));
}

void SessionWindow::closeEvent(QCloseEvent *e)
{
    newTurn();
    m_poll.stop();
    drop();
    m_start->setEnabled(true);
    m_pages->setCurrentIndex(0);
    QWidget::closeEvent(e);
}

} // namespace updraft::fleet_ui
