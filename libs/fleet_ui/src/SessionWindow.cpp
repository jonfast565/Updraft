#include "updraft/fleet_ui/SessionWindow.h"
#include "updraft/fleet_ui/Choices.h"

#include "updraft/ui_style/InfoBubble.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet_ui/PushController.h"
#include "updraft/fleet_ui/PushPlanner.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/keys/MachineDesk.h"
#include "updraft/keys/SigningKey.h"
#include "updraft/qt_convert/QtJson.h"

#include <QCloseEvent>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QMetaObject>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui {

using ui_style::Tone;
using Standing = certs::EnrolledMachine::Standing;

namespace {
QString printOf(const std::string &key) { return QString::fromStdString(KeyFingerprint::of(key)); }
}

SessionWindow::SessionWindow(fleet::CommandAction action, QtFleetClient *client, const QString &machine, const QString &machineName, QSettings *settings, QWidget *parent)
    : QWidget(parent, Qt::Window), m_client(client), m_machine(machine), m_name(QString::fromStdString(fleet::SignerLabel::revealed(machineName.simplified().toStdString()))),
      m_action(action), m_settings(settings ? settings : &m_ownSettings), m_poll(client), m_pages(new QStackedWidget)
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
    m_minutes = new QSpinBox;
    m_minutes->setRange(1, fleet::SessionGrant::kMaxMinutes);
    m_minutes->setValue(m_settings->value("desk/minutes", 30).toInt());
    m_minutes->setSuffix(tr(" minutes"));
    m_minutes->setAccessibleName(tr("Longest duration"));
    m_wait = new QSpinBox;
    m_wait->setRange(1, 24 * 60);
    m_wait->setValue(m_settings->value("desk/wait", 15).toInt());
    m_wait->setSuffix(tr(" minutes"));
    m_wait->setAccessibleName(tr("How long to wait for the machine"));
    m_keyFile = new QLineEdit(m_settings->value("desk/keyfile").toString());
    m_start = new QPushButton(words.start);
    m_start->setObjectName(QStringLiteral("primary"));
    m_start->setAccessibleName(words.start);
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
    m_keyField = FileField::signingKey(m_keyFile);
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    if (what) form->addRow(tr("Ask to"), what);
    form->addRow(tr("For at most"), m_minutes);
    form->addRow(tr("Wait for the machine for"), m_wait);
    form->addRow(tr("Signing key"), m_keyField);
    auto *buttons = new QHBoxLayout;
    buttons->addWidget(m_start);
    buttons->addStretch(1);

    auto *card = new QFrame;
    card->setObjectName(QStringLiteral("card"));
    card->setMaximumWidth(620);
    auto *cl = new QVBoxLayout(card);
    cl->setContentsMargins(24, 24, 24, 24);
    cl->setSpacing(14);
    cl->addLayout(ui_style::InfoBubble::beside(title, tr("this connection"), words.more));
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

QString SessionWindow::knownAs() const { return m_settings->value("desk/names/" + m_machine).toString(); }

void SessionWindow::onAnswered(const std::string &key, const std::string &code, bool known)
{
    if (key != m_enrolled.key) {   // whoever answers, it must be the machine the server lists: only that one can be compared
        hangUp();
        return onEnded(QStringLiteral("key-changed"));
    }
    m_verified = known;
    m_verify->setVisible(!known);
    if (known) return m_settings->setValue("desk/names/" + m_machine, m_name);
    const QString title = m_enrolled.standing == Standing::Open ? tr("Nobody has vouched for this machine.") : tr("This machine was called “%1” before.").arg(knownAs());
    m_verifyText->setText(tr("%1 Something else could be posing as %2, so nothing you type is sent yet.").arg(title, m_name) + QLatin1Char('\n') +
                          howToCompare(QString::fromStdString(code), printOf(key)));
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
    m_settings->setValue("desk/names/" + m_machine, m_name);
    m_verify->hide();
    if (m_enrolled.standing == Standing::Open) vouch();
    accepted();
}

// Who may not vouch has compared it for themself: the session goes on, and the next one asks again.
void SessionWindow::vouch()
{
    std::string why;
    const auto body = keys::MachineDesk(keys::KeyRing::shared(), keys::KnownFleet::shared()).vouch(m_enrolled, base::Time::now(), &why);
    if (body) m_client->request("POST", QStringLiteral("/admin/machines/%1/vouch").arg(m_machine), QByteArray::fromStdString(body->dump()), [](int, const QJsonObject &) {});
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
    const auto key = keys::SigningKey::load(m_keyField->key());
    const auto me = key.ok() ? keys::KnownFleet::shared().holder(keys::SigningKey::publicKeyOf(key.key)) : std::nullopt;
    return PushPlanner::highestSerial(m_client->commands(), me ? me->id : std::string());
}

// Why the machines would refuse this command from this key, going by the trust file.
QString SessionWindow::keyProblem(fleet::CommandAction action) const
{
    const auto key = keys::SigningKey::load(m_keyField->key());
    if (!key.ok()) return QString::fromStdString(key.error);
    if (!m_trust.file()) return {};   // sending says what is missing
    return QString::fromStdString(fleet::Rights::signingProblem(m_trust, action, fleet::KeyFingerprint::of(keys::SigningKey::publicKeyOf(key.key)), false));
}

void SessionWindow::begin()
{
    m_problem->hide();
    m_settings->setValue("desk/minutes", m_minutes->value());
    m_settings->setValue("desk/wait", m_wait->value());
    m_settings->setValue("desk/keyfile", QString::fromStdString(m_keyField->key().path()));
    m_keyField->remember();
    m_start->setEnabled(false);
    m_client->request("GET", QStringLiteral("/admin/desk"), {}, [this, turn = ++m_turn](int status, const QJsonObject &o) {
        if (turn != m_turn) return;
        if (status != 200 && status != 404) return fail(tr("The fleet server cannot be reached."));
        if (!o.value(u"enabled").toBool()) return fail(tr("The fleet server does not relay sessions. Start it with --desk."));
        const QString url = o.value(u"url").toString();
        const QString own = QStringLiteral("%1://%2:%3").arg(o.value(u"scheme").toString(), m_client->server().host()).arg(o.value(u"port").toInt());
        const std::string relay = (url.isEmpty() ? own : url).toStdString();
        m_client->request("GET", QStringLiteral("/admin/enrolment"), {}, [this, turn, relay](int code, const QJsonObject &list) {
            if (turn != m_turn) return;
            if (code != 200) return fail(tr("The fleet server does not say which key this machine has."));
            recognise(list, relay);
        });
    });
}

// The list is the server's; what it says of a key counts only as far as it can be checked here.
void SessionWindow::recognise(const QJsonObject &enrolment, const std::string &relay)
{
    const auto all = keys::MachineDesk(keys::KeyRing::shared(), keys::KnownFleet::shared()).read(QtJson::fromQt(enrolment));
    const auto it = std::find_if(all.begin(), all.end(), [id = m_machine.toStdString()](const certs::EnrolledMachine &m) { return m.machine == id; });
    if (it == all.end()) return fail(tr("This machine has not joined the fleet."));
    m_enrolled = *it;
    if (m_enrolled.access != "open") return fail(tr("%1 is not let in (Machines, Joining).").arg(m_name));
    if (m_enrolled.standing == Standing::Broken)
        return fail(tr("The key of %1 does not follow from the one %2 vouched for. Something may be posing as it. It has to join again (Machines, Joining).").arg(m_name, QString::fromStdString(m_enrolled.byName)));
    askFor(relay);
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
    PushController::send(m_client, *built.command, m_keyField->key(), [this, g, keys, turn = m_turn](bool ok, const QString &message) {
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
    // The name comes from the fleet server, which could swap two of them: a machine that was called something else is compared again.
    const bool compare = m_enrolled.standing == Standing::Open || (!knownAs().isEmpty() && knownAs() != m_name);
    m_verified = false;
    m_verify->hide();
    connectTo(std::make_unique<RelayLink>(RelayLink::Options{g.relay, g.session, RelayLink::Role::Viewer, ticket, {}}), g, std::move(keys), compare ? std::string() : m_enrolled.key);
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
    drop();
    m_verify->hide();
    if (reason != u"key-changed") return fail(this->reason(reason));
    fail(tr("Something else than %1 answered: it has another key than the machine you asked. Nothing was sent to it.").arg(m_name));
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
