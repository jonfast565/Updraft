#include "updraft/console_core/ConsoleCore.h"

#include "ConsoleLinks.h"

#include "updraft/fleet_forms/KnownServers.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Time.h"
#include "updraft/console_core/CommandSender.h"
#include "updraft/console_core/DraftWatcher.h"
#include "updraft/console_core/FleetEvents.h"
#include "updraft/console_core/FleetHealth.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/console_core/MachineAccounts.h"
#include "updraft/console_core/MachineMetrics.h"
#include "updraft/console_core/MachineOrders.h"
#include "updraft/console_core/PendingWatcher.h"
#include "updraft/console_core/Publishing.h"
#include "updraft/console_core/PushAgain.h"
#include "updraft/console_core/ResultsDesk.h"
#include "updraft/console_core/RolloutPlans.h"
#include "updraft/console_core/ScriptDesk.h"
#include "updraft/console_core/ServerAccount.h"
#include "updraft/console_core/ServerCalls.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandContext.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/fleet/CommandVerifier.h"
#include "updraft/fleet/SentCommand.h"
#include "updraft/fleet/SerialsJson.h"
#include "updraft/fleet/VerifiedCommand.h"
#include "updraft/fleet_forms/FleetSorting.h"
#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/fleet_forms/JobControls.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_forms/PrivateScripts.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/ServerReason.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/rule_lang/RuleParser.h"

#include <QFileDialog>
#include <QJsonDocument>

#include <algorithm>

namespace updraft::fleet_ui
{

using ui_style::Tone;

ConsoleCore::ConsoleCore(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_session(new SessionController(client, this)),
      m_trust(new FleetTrust(client, this)),
      m_serverAccount(new ServerAccount(client, m_trust, this)),
      m_joinDesk(new JoinDesk(client, this)),
      m_pending(new PendingWatcher(client, this)),
      m_drafts(new DraftWatcher(client, this)),
      m_private(new PrivateScripts(client, this)),
      m_sorting(new FleetSorting(client, m_session, this)),
      m_sender(new CommandSender({ client, m_session, m_trust, m_joinDesk, m_pending, m_drafts, m_private }, this)),
      m_calls(new ServerCalls(client, m_session, this)),
      m_orders(new MachineOrders(client, m_sender, m_calls, &m_scriptNames, this))
{
    using C = QtFleetClient;
    using S = SessionController;

    connect(m_session, &SessionController::changed, this, &ConsoleCore::tellStatus); // ended, or signed in again
    connect(m_client, &C::keyWanted, this, &ConsoleCore::askForKey);
    connect(m_client, &C::connectionChanged, this, &ConsoleCore::onConnection);
    connectAnswers();
    connect(m_pending, &PendingWatcher::notice, this, &ConsoleCore::notice);
    connect(m_drafts, &DraftWatcher::notice, this, &ConsoleCore::notice);
    connect(m_sender, &CommandSender::notice, this, &ConsoleCore::notice);
    connect(m_orders, &MachineOrders::notice, this, &ConsoleCore::notice);
    connect(m_calls, &ServerCalls::notice, this, &ConsoleCore::notice);

    const auto onChanged = [this]
    {
        m_private->setMachines(m_joinDesk->machines());
    };

    connect(m_joinDesk, &JoinDesk::changed, m_private, onChanged);
    connect(m_private, &PrivateScripts::listWanted, m_joinDesk, &JoinDesk::load);

    const auto onConnectionChanged = [this](bool ok)
    {
        if (ok && m_session->gate()->may("operator"))
        {
            m_joinDesk->load();
        }
    };

    connect(m_client, &C::connectionChanged, this, onConnectionChanged);
    connect(m_trust, &FleetTrust::changed, this, &ConsoleCore::trustChanged);

    const auto onKeySwitched = [this]
    {
        m_private->savedKeysChanged();
        showNotice(QStringLiteral("Your new key has its certificate and approves from now on."), Tone::Success);
    };

    connect(m_trust, &FleetTrust::keySwitched, this, onKeySwitched);
    connect(m_session, &S::serverChosen, this, &ConsoleCore::serverChosen);

    const auto onConnected = [this](const QUrl& url)
    {
        m_opening = true;
        emit connecting(url);
        m_client->startPolling();
    };

    connect(m_session, &S::connected, this, onConnected);
    connectDesks();
    trustChanged();
}

ConsoleCore::~ConsoleCore() = default;

bool ConsoleCore::operatorOrSay()
{
    return m_sender->operatorOrSay();
}

QStringList ConsoleCore::selectedMachines() const
{
    return m_selected ? m_selected() : QStringList();
}

void ConsoleCore::stage(const rollout::Plan& plan, std::function<void()> saved)
{
    if (m_stage)
    {
        m_stage(plan, std::move(saved));
    }
}

void ConsoleCore::trustChanged()
{
    m_pending->setTrust(m_trust->trust());
    m_private->setTrust(m_trust->trust());

    if (m_client->connected() && m_session->gate()->may("operator"))
    {
        m_joinDesk->load(); // whose word counts for a machine's key
    }
}

void ConsoleCore::follow(Publishing* publishing)
{
    const auto choose = [this, publishing]
    {
        publishing->setServer(m_client->server().toString(), m_serverAccount->approves());
    };

    connect(m_serverAccount, &ServerAccount::changed, publishing, choose);
    connect(publishing, &Publishing::trustSeen, m_trust, &FleetTrust::refresh);
    choose();
}

void ConsoleCore::follow(RolloutPlans* plans)
{
    plans->setPrivate(m_private);

    const auto nameOf = [this](const std::string& id)
    {
        return m_joinDesk->nameOf(QString::fromStdString(id));
    };

    const auto doubtsOf = [this](const std::vector<std::string>& ids)
    {
        return m_joinDesk->doubts(ids);
    };

    plans->setNames({ nameOf, doubtsOf });

    const auto trust = [this, plans]
    {
        plans->setTrust(m_trust->trust());
    };

    connect(m_trust, &FleetTrust::changed, plans, trust);
    trust();
}

void ConsoleCore::onConnection(bool ok, const QString& problem)
{
    const bool configured = m_client->configured();
    const int now = ok ? 1 : 0;
    if (configured && now != m_lastConnected)
    {
        if (ok || m_lastConnected != -1)
        {
            emit logged(ok ? QStringLiteral("Connected to %1").arg(m_client->server().host()) : problem,
                        ok ? Tone::Success : Tone::Danger);
        }

        if (m_lastConnected == 1 && !ok)
        {
            emit notificationRaised(FleetEvents::connectionLost(problem));
        }

        if (m_lastConnected == 0 && ok && m_haveBaseline)
        {
            emit notificationRaised(FleetEvents::connectionRestored());
        }

        m_lastConnected = now;
    }

    tellStatus();

    if (!std::exchange(m_opening, false))
    {
        return;
    }

    if (ok)
    {
        KnownServers::used(m_client->server());
    }

    emit opened(ok, problem);
}

void ConsoleCore::connectAnswers()
{
    using C = QtFleetClient;

    const auto onMachinesChanged = [this]
    {
        m_gotMachines = true;
        checkEvents();
    };

    connect(m_client, &C::machinesChanged, this, onMachinesChanged);

    const auto onCommandsChanged = [this]
    {
        m_gotCommands = true;
        checkEvents();
    };

    connect(m_client, &C::commandsChanged, this, onCommandsChanged);

    const auto onComplianceChanged = [this]
    {
        m_gotCompliance = true;
        loadRules();
        checkEvents();
    };

    connect(m_client, &C::complianceChanged, this, onComplianceChanged);
}

// The script editor, the results views and sending again.
void ConsoleCore::connectDesks()
{
    m_desk = new ScriptDesk(m_client, ConsoleLinks::ofScripts(this), {}, this);
    m_resultsDesk = new ResultsDesk(m_client, this);
    m_resultsDesk->setNames(&m_scriptNames);
    connect(m_resultsDesk, &ResultsDesk::notificationRaised, this, &ConsoleCore::notificationRaised);
    m_pushAgain = new PushAgain(m_client, ConsoleLinks::ofPushes(this), this);
}

void ConsoleCore::tellStatus()
{
    emit statusChanged(m_client->configured() && !m_session->ended(), m_client->connected() && !m_session->ended(),
                       needsAttention());
}

int ConsoleCore::needsAttention() const
{
    return int(FleetHealth::attention(m_client->machines(), QDateTime::currentDateTimeUtc(), 100000).size());
}

// The first complete poll is the baseline; every later poll is compared with the one before it.
void ConsoleCore::checkEvents()
{
    tellStatus();

    if (!m_gotMachines || !m_gotCompliance || !m_gotCommands)
    {
        return;
    }

    const FleetSnapshot now = FleetEvents::snapshot(m_client->machines(), m_client->compliance(), m_client->commands());

    if (m_haveBaseline)
    {
        for (const notify::Notification& n : FleetEvents::diff(m_baseline, now))
        {
            emit notificationRaised(n);
        }
    }

    m_baseline = now;
    m_haveBaseline = true;
}

void ConsoleCore::loadRules()
{
    const auto done = [this](int status, const QJsonObject& body)
    {
        if (status == 200)
        {
            setRules(body.value(u"rules").toArray());
        }
    };

    m_client->poll(QStringLiteral("/admin/rules"), done);
}

void ConsoleCore::setRules(const QJsonArray& rules)
{
    m_rules = rules;
    emit rulesChanged();
}

void ConsoleCore::saveRules(const QJsonArray& rules)
{
    auto done = [this, rules](int status, const QJsonObject& body)
    {
        if (status == 401 && m_session->ended())
        {
            auto again = [this, rules]
            {
                saveRules(rules);
            };

            m_session->rememberUnsent(QStringLiteral("Your change to the rules"), std::move(again));
        }

        if (status == 200)
        {
            setRules(body.value(u"rules").toArray());
            m_client->refresh();
            showNotice(QStringLiteral("Rules saved."), Tone::Success);
            return;
        }

        const QString why = body.value(u"message").toString();

        showNotice(status == 0 ? QStringLiteral("Can't reach the fleet server.")
                               : QStringLiteral("The server refused the rules: %1").arg(why),
                   Tone::Danger);
    };

    m_client->request("PUT", QStringLiteral("/admin/rules"),
                      QJsonDocument(QJsonObject{ { "rules", rules } }).toJson(QJsonDocument::Compact), std::move(done));
}

// Who a sent command was for; nobody when it is not listed any more, so that a person has to choose.
PushTarget ConsoleCore::targetOf(const QString& command) const
{
    PushTarget target;

    for (const QJsonValue& v : m_client->commands())
    {
        if (v[u"id"].toString() != command)
        {
            continue;
        }

        const QJsonObject to = v[u"targets"].toObject();

        target.all = to.value(u"all").toBool();

        for (const QJsonValue& g : to.value(u"host_groups").toArray())
        {
            target.groups.push_back(g.toString().toStdString());
        }

        for (const QJsonValue& m : to.value(u"machines").toArray())
        {
            target.machines.push_back(m.toString().toStdString());
        }
    }

    return target;
}

void ConsoleCore::openPush(fleet::CommandAction action, const QString& product, const QStringList& machines,
                           const fleet::Packages* packages, const QString& version, const PushTarget* target)
{
    if (!operatorOrSay() || !m_askToSend)
    {
        return;
    }

    SendWish wish;

    wish.action = action;
    wish.product = product;
    wish.version = version;
    wish.packages = packages ? std::optional(*packages) : std::nullopt;
    wish.target = target ? *target : PushTarget{ false, {}, QtText::toStd(machines) };

    m_askToSend(wish);
}

void ConsoleCore::openFiles(const files::Operation& op, const PushTarget& target)
{
    if (!operatorOrSay() || !m_askToSend)
    {
        return;
    }

    SendWish wish;

    wish.action = fleet::CommandAction::FileJob;
    wish.files = op;
    wish.target = target;

    m_askToSend(wish);
}

void ConsoleCore::openSession(fleet::CommandAction kind, const QString& machine, const QString& name)
{
    if (operatorOrSay() && m_openSession)
    {
        m_openSession(kind, machine, name);
    }
}

void ConsoleCore::askForKey()
{
    keys::KeyRing::shared().askAgain();

    const std::size_t before = m_private->keys();
    QString why;

    if (!keys::KeyRing::shared().all().empty())
    {
        m_private->openWithSaved(&why);
    }

    if (m_private->keys() > before)
    {
        return;
    }

    if (!why.isEmpty())
    {
        showNotice(why, Tone::Danger);
    }

    const QString file = QFileDialog::getOpenFileName(nullptr, QStringLiteral("The key that approved the script"),
                                                      QString::fromStdString(m_sender->lastKey().path()));

    if (file.isEmpty())
    {
        return;
    }

    why = m_private->openWith(keys::KeyRef::file(file.toStdString()));

    if (!why.isEmpty())
    {
        showNotice(why, Tone::Danger);
    }
}

void ConsoleCore::saveCsv(const QString& path, const std::string& csv)
{
    std::string why;
    const bool ok = base::Fs::writeFileAtomic(path.toStdString(), csv, base::Fs::Access::Private, &why);

    showNotice(ok ? QStringLiteral("Saved to %1, readable only by you.").arg(path)
                  : QStringLiteral("Couldn't save it: %1.").arg(QString::fromStdString(why)),
               ok ? Tone::Success : Tone::Danger);
}

void ConsoleCore::runFix(const QString& rule, const QStringList& machines)
{
    if (!operatorOrSay())
    {
        return;
    }

    for (const QJsonValue& v : m_rules)
    {
        const QJsonObject object = v.toObject();

        if (object.value(u"id").toString() != rule)
        {
            continue;
        }

        std::string why;
        const auto fix = fleet::RuleParser::fixFromJson(QtJson::fromQt(object.value(u"fix")), &why);

        if (!fix)
        {
            return showNotice(QStringLiteral("That fix can't be used: %1.").arg(QString::fromStdString(why)),
                              Tone::Danger);
        }

        if (fix->packages)
        {
            return openPush(fleet::CommandAction::Packages, {}, machines, &*fix->packages);
        }

        return m_desk->openFix(object.value(u"title").toString(), *fix, machines);
    }

    showNotice(QStringLiteral("That rule no longer exists."), Tone::Danger);
}

} // namespace updraft::fleet_ui
