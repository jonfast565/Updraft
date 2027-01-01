#include "updraft/session_ui/SessionDesk.h"

#include "updraft/console_core/ConsoleCore.h"

#include "updraft/session_ui/MachineLimits.h"

#include "updraft/base/BuildVersion.h"
#include "updraft/console_core/CommandSender.h"
#include "updraft/desk_net/RelayLink.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/Rights.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"
#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/model/KeyFingerprint.h"

#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QMetaObject>

#include <algorithm>
#include <utility>

namespace updraft::fleet_ui
{

using ui_style::Tone;

SessionDesk::SessionDesk(fleet::CommandAction action, ConsoleCore* core, const QString& machine,
                         const QString& machineName, QSettings* settings, Words words, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_machine(machine),
      m_name(SessionPeer::shown(machine, machineName)),
      m_poll(core->client()),
      m_action(action),
      m_settings(settings ? settings : &m_ownSettings),
      m_words(std::move(words)),
      m_peer(core->client(), m_machine, m_name)
{
    m_minutes = QString::number(m_settings->value("desk/minutes", 30).toInt());
    m_wait = QString::number(m_settings->value("desk/wait", 15).toInt());

    const QString file = m_settings->value("desk/keyfile").toString();
    if (!m_key.saved() && QFileInfo::exists(file))
    {
        m_key.use(file);
    }

    connect(&m_key, &packager_ui::KeyModel::changed, this, &SessionDesk::changed);
    connect(core->session(), &SessionController::changed, this, &SessionDesk::changed);    // the role
    connect(core->client(), &QtFleetClient::machinesChanged, this, &SessionDesk::changed); // what it can do
    m_poll.setInterval(2000);
    connect(&m_poll, &LiveTimer::timeout, this, &SessionDesk::pollCommand);
}

SessionDesk::~SessionDesk() = default;

void SessionDesk::setMinutes(const QString& minutes)
{
    m_minutes = minutes;
    emit changed();
}

void SessionDesk::setWait(const QString& minutes)
{
    m_wait = minutes;
    emit changed();
}

QString SessionDesk::outside(const QString& number, int most)
{
    bool ok = false;
    const int n = number.trimmed().toInt(&ok);
    if (ok && n >= 1 && n <= most)
    {
        return {};
    }

    return most == fleet::SessionGrant::kMaxMinutes ? tr("1 minute or more.") : tr("1 to %1 minutes.").arg(most);
}

QString SessionDesk::whyNot() const
{
    if (m_asking)
    {
        return tr("Asking the fleet server.");
    }

    if (const RoleGate* gate = m_core->session()->gate(); !gate->may("operator"))
    {
        return gate->why("operator");
    }

    if (const QString why = MachineLimits::why(m_core->client()->machine(m_machine), m_action); !why.isEmpty())
    {
        return why;
    }

    if (!minutesProblem().isEmpty() || !waitProblem().isEmpty())
    {
        return tr("Something above is not right yet.");
    }

    return m_key.ready() ? QString() : tr("Choose the approval key.");
}

QString SessionDesk::whenTold() const
{
    if (!m_core->client()->machine(m_machine).value(u"live").toString().isEmpty())
    {
        return tr("It gets the request at once");
    }

    return tr("It gets the request with its next report");
}

QString SessionDesk::waitingHint() const
{
    return waitMinutes() == 1 ? tr("The request is valid for one minute.")
                              : tr("The request is valid for %1 minutes.").arg(waitMinutes());
}

// One may have been saved in Settings or in another window. A file chosen here stays chosen.
void SessionDesk::lookedAt()
{
    if (m_key.file().isEmpty())
    {
        m_key.refresh();
    }
}

void SessionDesk::setHint(const QString& hint)
{
    m_hint = hint;
    emit changed();
}

void SessionDesk::setCapturing(bool on)
{
    m_capturing = on;

    if (live())
    {
        showHint();
    }
    else
    {
        emit changed();
    }
}

void SessionDesk::start()
{
    if (!whyNot().isEmpty() || !m_core->operatorOrSay())
    {
        return;
    }

    m_settings->setValue("desk/minutes", m_minutes.toInt());
    m_settings->setValue("desk/wait", waitMinutes());
    m_approver = m_key.key();

    if (!m_approver.path().empty())
    {
        m_settings->setValue("desk/keyfile", QString::fromStdString(m_approver.path()));
    }

    if (const QString unsaved = m_key.accepted(); !unsaved.isEmpty())
    {
        m_core->showNotice(unsaved, Tone::Warning);
    }

    m_problem.clear();
    m_asking = true;
    emit changed();

    const auto onAnswer = [this, self = QPointer(this), turn = ++m_turn](int status, const QJsonObject& o)
    {
        if (!self || turn != m_turn)
        {
            return;
        }

        gotRelay(status, o);
    };

    m_core->client()->request("GET", QStringLiteral("/admin/desk"), {}, onAnswer);
}

void SessionDesk::gotRelay(int status, const QJsonObject& o)
{
    if (status != 200 && status != 404)
    {
        return fail(tr("The fleet server cannot be reached."));
    }

    if (!o.value(u"enabled").toBool())
    {
        return fail(tr("The fleet server does not relay sessions. Start it with --desk."));
    }

    const QString url = o.value(u"url").toString();
    const QString own = QStringLiteral("%1://%2:%3")
                            .arg(o.value(u"scheme").toString(), m_core->client()->server().host())
                            .arg(o.value(u"port").toInt());

    recognise((url.isEmpty() ? own : url).toStdString());
}

void SessionDesk::recognise(const std::string& relay)
{
    auto name = [this, self = QPointer(this), relay, turn = m_turn](const QString& why, const std::string& key)
    {
        if (!self || turn != m_turn)
        {
            return;
        }

        if (!why.isEmpty())
        {
            return fail(why);
        }

        askFor(relay, key);
    };

    m_peer.look(std::move(name));
}

// A session is asked for and joined at once, so it can't wait for a second person's signature.
QString SessionDesk::whyNotApprove() const
{
    const Trust& trust = m_core->fleetTrust()->trust();

    if (!trust.file())
    {
        return {}; // sending says what is missing
    }

    if (m_core->sender()->needsTwo(m_action))
    {
        return tr("This needs two approvals, and a session can't wait for the second.");
    }

    const auto key = keys::ApprovalKey::load(m_approver);

    if (!key.ok())
    {
        return QString::fromStdString(key.error);
    }

    return QString::fromStdString(
        fleet::Rights::approvalProblem(trust, m_action, KeyFingerprint::of(keys::ApprovalKey::publicKeyOf(key.key)),
                                       false, m_minutes.toInt() > fleet::SessionGrant::kUsualMinutes));
}

// A new session with keys of its own, asked for with an approved command.
void SessionDesk::askFor(const std::string& relay, const std::string& knownKey)
{
    if (const QString why = whyNotApprove(); !why.isEmpty())
    {
        m_key.offerOther();
        return fail(why);
    }

    const sealed::Handshake::KeyPair keys = sealed::Handshake::KeyPair::make();
    fleet::SessionGrant grant;
    grant.session = fleet::SessionGrant::newSession();
    grant.minutes = m_minutes.toInt();
    grant.viewerKey = keys.publicKey;
    grant.relay = relay;
    const auto built = command(grant, m_core->sender()->lastSerial());

    if (!built.command)
    {
        return fail(QString::fromStdString(built.error));
    }

    m_command = QString::fromStdString(built.command->id);

    auto done = [this, self = QPointer(this), grant, keys, knownKey, turn = m_turn](bool ok, const QString& message)
    {
        if (!self || turn != m_turn)
        {
            return;
        }

        if (!ok)
        {
            return fail(message);
        }

        const QByteArray body = QByteArray::fromStdString(base::Json().set("session", grant.session).dump());

        auto onTicket = [this, self, grant, keys, knownKey, turn](int status, const QJsonObject& o)
        {
            if (!self || turn != m_turn)
            {
                return;
            }

            const QString ticket = o.value(u"ticket").toString();

            if (status != 200 || ticket.isEmpty())
            {
                return fail(tr("The fleet server gave no access to its relay. It may need an update."));
            }

            join(grant, keys, knownKey, ticket.toStdString());
        };

        m_core->client()->request("POST", QStringLiteral("/admin/desk/ticket"), body, std::move(onTicket));
    };

    m_core->sender()->sendCommand(*built.command, m_approver, std::move(done));
}

void SessionDesk::join(const fleet::SessionGrant& g, sealed::Handshake::KeyPair keys, const std::string& knownKey,
                       const std::string& ticket)
{
    using desk_net::RelayLink;

    m_verified = m_verifying = m_asking = false;
    m_inSession = true;
    connectTo(
        std::make_unique<RelayLink>(RelayLink::Options
        {
            g.relay,
            g.session,
            RelayLink::Role::Viewer,
            ticket,
            {}
        }), g,
        std::move(keys), knownKey);
    m_poll.setTopics({ QStringLiteral("command:") + m_command });
    m_poll.start();
    emit changed();
}

void SessionDesk::later(int turn, std::function<void()> f)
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

// Until the machine appears, its answer to the command may already say that it will not.
void SessionDesk::pollCommand()
{
    if (live() || !connected())
    {
        return m_poll.stop();
    }

    auto done = [this, self = QPointer(this), turn = m_turn](int status, const QJsonObject& o)
    {
        if (!self || turn != m_turn || live() || status != 200)
        {
            return;
        }

        const QJsonObject value = o.value(u"machines").toArray().at(0).toObject();
        const QString outcome = value.value(u"outcome").toString();
        const QString code = value.value(u"code").toString();
        if (outcome == u"applied" && code == u"started")
        {
            requested();
        }
        else if (!outcome.isEmpty())
        {
            onEnded(code);
        }
    };

    m_core->client()->poll(QStringLiteral("/admin/commands/%1/machines").arg(m_command), std::move(done));
}

void SessionDesk::onAnswered(const std::string& key, const std::string& code, bool known)
{
    if (!m_peer.is(key))
    {
        // whoever answers, it must be the machine the server lists: only that one can be compared
        hangUp();
        return onEnded(QStringLiteral("key-changed"));
    }

    m_verified = known;
    m_verifying = !known;
    m_verifyText = known ? QString()
                         : tr("%1 Something else could be posing as %2, so nothing you type is sent yet.")
                                   .arg(m_peer.doubt(), m_name) +
                               QLatin1Char('\n') + howToCompare(QString::fromStdString(code), SessionPeer::print(key));
    emit changed();
}

// Only this makes a key the machine's: a relay can choose what answers, but not press the button.
void SessionDesk::compared(bool same)
{
    if (!connected() || !m_verifying)
    {
        return;
    }

    if (!same)
    {
        hangUp();
        return onEnded(QStringLiteral("codes-differ"));
    }

    m_verified = true;
    m_verifying = false;
    m_peer.compared();
    accepted();
    emit changed();
}

void SessionDesk::end()
{
    if (connected())
    {
        hangUp();
    }
}

void SessionDesk::askToEnd(bool closing)
{
    if (!live())
    {
        return end();
    }

    auto peer = [this, closing]
    {
        if (!closing)
        {
            return end();
        }

        m_leaving = true;
        emit closeWanted();
    };

    m_asksEnd = m_sure.ask({ tr("End the session?"), lost(), tr("End") }, std::move(peer));
}

QString SessionDesk::timeLeft(std::int64_t ends, double roundTripMs)
{
    const auto left = std::max<std::int64_t>(0, ends - QDateTime::currentMSecsSinceEpoch()) / 1000;

    return tr("%1 · %2 ms")
        .arg(left >= 120 ? tr("%1 minutes left").arg(left / 60) : tr("%1 seconds left").arg(left))
        .arg(roundTripMs, 0, 'f', 0);
}

void SessionDesk::backToForm()
{
    m_inSession = m_asking = false;
    emit changed();
}

void SessionDesk::fail(const QString& why)
{
    m_problem = why;
    backToForm();
}

void SessionDesk::onEnded(const QString& reason)
{
    newTurn();
    m_poll.stop();
    m_sure.takeBack(m_asksEnd);
    drop();
    m_verifying = false;

    const QString older = reason == u"protocol" ? MachineLimits::older(m_core->client()->machine(m_machine), m_name,
                                                                       QString::fromLatin1(base::BuildVersion::text()))
                                                : QString();
    if (!older.isEmpty())
    {
        return fail(older);
    }

    fail(
        reason == u"key-changed"
            ? tr("Something else than %1 answered: it has another key than the machine you asked. Nothing was sent to it.")
                  .arg(m_name)
            : this->reason(reason));
}

void SessionDesk::requestHere(const fleet::BuiltCommand& built, const QString& summary, PushController::Done done)
{
    m_approvesHere = true;
    m_core->sender()->requestControl(built, summary, {}, std::move(done));
    m_approvesHere = false;
}

} // namespace updraft::fleet_ui
