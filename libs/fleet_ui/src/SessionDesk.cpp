#include "updraft/fleet_ui/SessionDesk.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/fleet/CommandSigner.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QMetaObject>

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui {

using ui_style::Tone;

SessionDesk::SessionDesk(fleet::CommandAction action, ConsoleCore *core, const QString &machine, const QString &machineName, QSettings *settings, Words words, QObject *parent)
    : QObject(parent), m_core(core), m_machine(machine), m_name(QString::fromStdString(fleet::SignerLabel::revealed(machineName.simplified().toStdString()))), m_poll(core->client()),
      m_action(action), m_settings(settings ? settings : &m_ownSettings), m_words(std::move(words)), m_peer(SessionPeer::pinned(m_settings, m_machine, m_name)), m_key(SignQuestion().role)
{
    m_minutes = QString::number(m_settings->value("desk/minutes", 30).toInt());
    m_wait = QString::number(m_settings->value("desk/wait", 15).toInt());
    m_operator = m_settings->value("desk/operator").toString();
    const auto &who = core->session()->session();
    if (who && !who->shared) m_operator = QString::fromStdString(who->displayName.empty() ? who->user : who->displayName);
    const QString file = m_settings->value("desk/keyfile").toString();
    if (!m_key.saved() && QFileInfo::exists(file)) m_key.use(file);
    connect(&m_key, &packager_ui::KeyModel::changed, this, &SessionDesk::changed);
    connect(core->session(), &SessionController::changed, this, &SessionDesk::changed);   // the role
    m_poll.setInterval(2000);
    connect(&m_poll, &LiveTimer::timeout, this, &SessionDesk::pollCommand);
}

SessionDesk::~SessionDesk() = default;

// ---------- the form

void SessionDesk::setOperatorName(const QString &name)
{
    m_operator = name;
    m_named = true;
    emit changed();
}

void SessionDesk::setMinutes(const QString &minutes)
{
    m_minutes = minutes;
    emit changed();
}

void SessionDesk::setWait(const QString &minutes)
{
    m_wait = minutes;
    emit changed();
}

QString SessionDesk::nameProblem() const
{
    const QString name = m_operator.trimmed();
    if (name.isEmpty()) return m_named ? m_words.needsName : QString();
    const bool plain = std::none_of(name.begin(), name.end(), [](QChar c) { return c.category() == QChar::Other_Control; });
    return name.size() <= 80 && plain ? QString() : tr("One line of at most 80 characters.");
}

QString SessionDesk::outside(const QString &number, int most)
{
    bool ok = false;
    const int n = number.trimmed().toInt(&ok);
    return ok && n >= 1 && n <= most ? QString() : tr("1 to %1 minutes.").arg(most);
}

QString SessionDesk::whyNot() const
{
    if (m_asking) return tr("Asking the fleet server.");
    if (const RoleGate *gate = m_core->session()->gate(); !gate->may("operator")) return gate->why("operator");
    if (m_operator.trimmed().isEmpty()) return m_words.needsName;
    if (!nameProblem().isEmpty() || !minutesProblem().isEmpty() || !waitProblem().isEmpty()) return tr("Something above is not right yet.");
    return m_key.ready() ? QString() : tr("Choose the signing key.");
}

QString SessionDesk::whenTold() const
{
    for (const QJsonValue &m : m_core->client()->machines())
        if (m[u"id"].toString() == m_machine && !m[u"live"].toString().isEmpty()) return tr("It has a line to the server open, so it gets the request at once.");
    return tr("It gets the request at its next report.");
}

QString SessionDesk::waitingHint() const { return waitMinutes() == 1 ? tr("The request is valid for one minute.") : tr("The request is valid for %1 minutes.").arg(waitMinutes()); }

void SessionDesk::setHint(const QString &hint)
{
    m_hint = hint;
    emit changed();
}

void SessionDesk::setCapturing(bool on)
{
    m_capturing = on;
    if (live()) showHint();
    else emit changed();
}

// ---------- asking for it

void SessionDesk::begin(bool compareAnyway)
{
    if (!whyNot().isEmpty() || !m_core->operatorOrSay()) return;
    m_settings->setValue("desk/operator", m_operator.trimmed());
    m_settings->setValue("desk/minutes", m_minutes.toInt());
    m_settings->setValue("desk/wait", waitMinutes());
    m_signer = m_key.key();
    if (!m_signer.path().empty()) m_settings->setValue("desk/keyfile", QString::fromStdString(m_signer.path()));
    if (const QString unsaved = m_key.accepted(); !unsaved.isEmpty()) m_core->showNotice(unsaved, Tone::Warning);
    m_problem.clear();
    m_keyChanged = false;
    m_asking = true;
    emit changed();
    QtFleetClient *client = m_core->client();
    client->request("GET", QStringLiteral("/admin/desk"), {}, [this, self = QPointer(this), client, compareAnyway, turn = ++m_turn](int status, const QJsonObject &o) {
        if (!self || turn != m_turn) return;
        if (status != 200 && status != 404) return fail(tr("The fleet server cannot be reached."));
        if (!o.value(u"enabled").toBool()) return fail(tr("The fleet server does not relay sessions. Start it with --desk."));
        const QString url = o.value(u"url").toString();
        const QString own = QStringLiteral("%1://%2:%3").arg(o.value(u"scheme").toString(), client->server().host()).arg(o.value(u"port").toInt());
        recognise(compareAnyway, (url.isEmpty() ? own : url).toStdString());
    });
}

void SessionDesk::recognise(bool compareAnyway, const std::string &relay)
{
    m_peer->look(compareAnyway, [this, self = QPointer(this), relay, turn = m_turn](const QString &why, const std::string &key) {
        if (!self || turn != m_turn) return;
        if (!why.isEmpty()) return fail(why);
        askFor(relay, key);
    });
}

// A session is asked for and joined at once, so it can't wait for a second person's signature.
QString SessionDesk::whyNotSign() const
{
    if (m_keys.empty()) return {};
    if (m_keys.needsCosign(m_action)) return tr("This needs two signatures, and a session can't wait for the second.");
    const auto key = keys::SigningKey::load(m_signer);
    if (!key.ok()) return QString::fromStdString(key.error);
    return QString::fromStdString(m_keys.signingProblem(m_action, fleet::KeyFingerprint::of(fleet::CommandSigner::publicKeyOf(key.key)), false));
}

// A new session with keys of its own, asked for with a signed command.
void SessionDesk::askFor(const std::string &relay, const std::string &knownKey)
{
    if (const QString why = whyNotSign(); !why.isEmpty()) return fail(why);
    const sealed::Handshake::KeyPair keys = sealed::Handshake::KeyPair::make();
    fleet::SessionGrant g;
    g.session = fleet::SessionGrant::newSession();
    g.minutes = m_minutes.toInt();
    g.viewerKey = keys.publicKey;
    g.relay = relay;
    const auto built = command(g, m_core->lastSerial());
    if (!built.command) return fail(QString::fromStdString(built.error));
    m_command = QString::fromStdString(built.command->id);
    m_core->sendCommand(*built.command, m_signer, [this, self = QPointer(this), g, keys, knownKey, turn = m_turn](bool ok, const QString &message) {
        if (!self || turn != m_turn) return;
        if (!ok) return fail(message);
        const QByteArray body = QByteArray::fromStdString(base::Json().set("session", g.session).dump());
        m_core->client()->request("POST", QStringLiteral("/admin/desk/ticket"), body, [this, self, g, keys, knownKey, turn](int status, const QJsonObject &o) {
            if (!self || turn != m_turn) return;
            const QString ticket = o.value(u"ticket").toString();
            if (status != 200 || ticket.isEmpty()) return fail(tr("The fleet server gave no access to its relay. It may need an update."));
            join(g, keys, knownKey, ticket.toStdString());
        });
    });
}

void SessionDesk::join(const fleet::SessionGrant &g, sealed::Handshake::KeyPair keys, const std::string &knownKey, const std::string &ticket)
{
    using desk_net::RelayLink;
    m_verified = m_verifying = m_asking = false;
    m_inSession = true;
    connectTo(std::make_unique<RelayLink>(RelayLink::Options{g.relay, g.session, RelayLink::Role::Viewer, ticket, {}}), g, std::move(keys), knownKey);
    m_poll.setTopics({QStringLiteral("command:") + m_command});
    m_poll.start();
    emit changed();
}

void SessionDesk::later(int turn, std::function<void()> f)
{
    QMetaObject::invokeMethod(this, [this, turn, f = std::move(f)] { if (turn == m_turn) f(); }, Qt::QueuedConnection);
}

// Until the machine appears, its answer to the command may already say that it will not.
void SessionDesk::pollCommand()
{
    if (live() || !connected()) return m_poll.stop();
    m_core->client()->poll(QStringLiteral("/admin/commands/%1/machines").arg(m_command), [this, self = QPointer(this), turn = m_turn](int status, const QJsonObject &o) {
        if (!self || turn != m_turn || live() || status != 200) return;
        const QJsonObject r = o.value(u"machines").toArray().at(0).toObject();
        const QString outcome = r.value(u"outcome").toString(), code = r.value(u"code").toString();
        if (outcome == u"applied" && code == u"started") requested();
        else if (!outcome.isEmpty()) onEnded(code);
    });
}

// ---------- which machine answered

void SessionDesk::onAnswered(const std::string &key, const std::string &code, bool known)
{
    m_answerKey = key;
    m_verified = known;
    m_verifying = !known;
    m_verifyText = known ? QString()
                         : tr("%1 Something else could be posing as %2, so nothing you type is sent yet.").arg(m_peer->doubt(key), m_name) + QLatin1Char('\n') +
                               howToCompare(QString::fromStdString(code), m_peer->print(key));
    emit changed();
}

// Only this makes a key the machine's: a relay can choose what answers, but not press the button.
void SessionDesk::compared(bool same)
{
    if (!connected() || !m_verifying) return;
    if (!same) {
        hangUp();
        return onEnded(QStringLiteral("codes-differ"));
    }
    m_verified = true;
    m_verifying = false;
    m_peer->compared(m_answerKey);
    accepted();
    emit changed();
}

// ---------- the end of it

void SessionDesk::end() { if (connected()) hangUp(); }

void SessionDesk::askToEnd(bool closing)
{
    if (!live()) return end();
    m_sure.ask({tr("End the session?"), m_words.lost, tr("End")}, [this, closing] {
        if (!closing) return end();
        m_leaving = true;
        emit closeWanted();
    });
}

void SessionDesk::backToForm()
{
    m_inSession = m_asking = false;
    emit changed();
}

void SessionDesk::fail(const QString &why)
{
    m_problem = why;
    backToForm();
}

void SessionDesk::onEnded(const QString &reason)
{
    newTurn();
    m_poll.stop();
    const std::string other = reason == u"key-changed" ? changedKey() : std::string();
    drop();
    m_verifying = false;
    m_keyChanged = !other.empty();
    fail(reason == u"key-changed" ? m_peer->changed(other) : this->reason(reason));
}

void SessionDesk::requestHere(const fleet::BuiltCommand &built, const QString &summary, PushController::Done done)
{
    m_signsHere = true;
    m_core->requestControl(built, summary, {}, std::move(done));
    m_signsHere = false;
}

} // namespace updraft::fleet_ui
