#include "updraft/fleet_ui/ConsoleCore.h"
#include "updraft/fleet_ui/MachineAccounts.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet_ui/FleetHealth.h"
#include "updraft/fleet_ui/JobControls.h"
#include "updraft/fleet_ui/MachineMetrics.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet_ui/Publishing.h"
#include "updraft/fleet_ui/Recent.h"
#include "updraft/fleet_ui/RolloutPlans.h"
#include "updraft/fleet_ui/ServerReason.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/keys/KnownFleet.h"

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
      m_sorting(new FleetSorting(client, m_session, this))
{
    using C = QtFleetClient;
    using S = SessionController;
    connect(m_session, &SessionController::changed, this, &ConsoleCore::tellStatus); // ended, or signed in again
    connect(m_client, &C::keyWanted, this, &ConsoleCore::askForKey);
    connect(m_client, &C::connectionChanged, this, &ConsoleCore::onConnection);
    connect(m_client, &C::machinesChanged, this,
            [this]
            {
                m_gotMachines = true;
                checkEvents();
            });
    connect(m_client, &C::commandsChanged, this,
            [this]
            {
                m_gotCommands = true;
                checkEvents();
            });
    connect(m_client, &C::complianceChanged, this,
            [this]
            {
                m_gotCompliance = true;
                loadRules();
                checkEvents();
            });
    connect(m_pending, &PendingWatcher::notice, this, &ConsoleCore::notice);
    connect(m_drafts, &DraftWatcher::notice, this, &ConsoleCore::notice);
    connect(m_joinDesk, &JoinDesk::changed, m_private,
            [this]
            {
                m_private->setMachines(m_joinDesk->machines());
            });
    connect(m_private, &PrivateScripts::listWanted, m_joinDesk, &JoinDesk::load);
    connect(m_client, &C::connectionChanged, this,
            [this](bool ok)
            {
                if (ok && m_session->gate()->may("operator"))
                {
                    m_joinDesk->load();
                }
            });
    connect(m_trust, &FleetTrust::changed, this, &ConsoleCore::trustChanged);
    connect(m_trust, &FleetTrust::keySwitched, this,
            [this]
            {
                m_private->savedKeysChanged();
                showNotice(QStringLiteral("Your new key has its certificate and approves from now on."), Tone::Success);
            });
    connect(m_session, &S::serverChosen, this, &ConsoleCore::serverChosen);
    connect(m_session, &S::connected, this,
            [this](const QUrl& url)
            {
                m_opening = true;
                emit connecting(url);
                m_client->startPolling();
            });
    connectDesks();
    trustChanged();
}

ConsoleCore::~ConsoleCore() = default;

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
    plans->setNames(
    {
        [this](const std::string& id)
        {
            return m_joinDesk->nameOf(QString::fromStdString(id));
        },
        [this](const std::vector<std::string>& ids)
        {
            return m_joinDesk->doubts(ids);
        }
    });
    const auto trust = [this, plans]
    {
        plans->setTrust(m_trust->trust());
    };

    connect(m_trust, &FleetTrust::changed, plans, trust);
    trust();
}

bool ConsoleCore::operatorOrSay()
{
    if (m_session->gate()->may("operator"))
    {
        return true;
    }

    showNotice(m_session->gate()->why("operator"), Tone::Neutral);
    return false;
}

QString ConsoleCore::connectWithToken(const QUrl& url, const QByteArray& token)
{
    const QString why = m_client->setServer(url, token);
    if (!why.isEmpty())
    {
        return why;
    }

    m_opening = true;
    emit connecting(url);
    m_session->useSharedToken(url, token);
    m_client->startPolling();
    return {};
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
        Recent::add(QStringLiteral("servers"), m_client->server().toString());
    }

    emit opened(ok, problem);
}

// The script editor, the results views and sending again.
void ConsoleCore::connectDesks()
{
    ScriptDesk::Console c;
    c.send = [this](const fleet::Command& command, const keys::KeyRef& key, const PrivateScripts::To& to,
                    PushController::Done done)
    {
        const BuiltCommand ready = needsTwo(command.action) ? fleet::CommandBuilder::byTwoPeople({ command, {} })
                                                            : BuiltCommand{ command, {} };

        if (!ready.command)
        {
            return done(false, QString::fromStdString(ready.error));
        }

        sendCommand(*ready.command, key, std::move(done), to);
    };

    c.privately = m_private;
    c.lastSerial = [this]
    {
        return lastSerial();
    };

    c.control = [this](const BuiltCommand& built, const QString& summary)
    {
        requestControl(built, summary);
    };

    c.lastKey = [this]
    {
        return m_lastKey;
    };

    c.rememberKey = [this](const keys::KeyRef& key)
    {
        m_lastKey = key;
    };

    c.stage = [this](const rollout::Plan& plan, std::function<void()> saved)
    {
        if (m_stage)
        {
            m_stage(plan, std::move(saved));
        }
    };

    c.notice = [this](const QString& text, Tone tone)
    {
        showNotice(text, tone);
    };

    c.named = [this](const QString& command, const QString& name)
    {
        m_scriptNames.remember(command, name);
    };

    c.selectedMachines = [this]
    {
        return m_selected ? m_selected() : QStringList();
    };

    m_desk = new ScriptDesk(m_client, std::move(c), {}, this);
    m_resultsDesk = new ResultsDesk(m_client, this);
    m_resultsDesk->setNames(&m_scriptNames);
    connect(m_resultsDesk, &ResultsDesk::notificationRaised, this, &ConsoleCore::notificationRaised);
    PushAgain::Console a;
    a.confirm = [this](const BuiltCommand& built, const QString& summary)
    {
        requestControl(built, summary, {}, {}, true);
    };

    a.script = [this](const ScriptRunRequest& r)
    {
        m_desk->offer(r);
    };

    a.needsTwo = [this](fleet::CommandAction action)
    {
        return needsTwo(action);
    };

    a.lastSerial = [this]
    {
        return lastSerial();
    };

    a.notice = [this](const QString& text, Tone tone)
    {
        showNotice(text, tone);
    };

    a.open = [this](const fleet::Command& c)
    {
        return m_private->open(c);
    };

    a.nameOf = [this](const QString& command)
    {
        return m_scriptNames.of(command);
    };

    a.trust = [this]
    {
        return m_trust->trust();
    };

    m_pushAgain = new PushAgain(m_client, std::move(a), this);
}

// An older server ignores the condition and answers with every machine: an answer that does not repeat it is not used.
void ConsoleCore::findMachines(const QString& where, Found done)
{
    m_client->poll(
        QStringLiteral("/admin/machines?where=") + QString::fromLatin1(QUrl::toPercentEncoding(where)),
        [where, done = std::move(done)](int status, const QJsonObject& body)
        {
            const QString said =
                body.value(u"message").toString(); // a proxy in between says nothing: that is still no answer
            if (status != 200)
            {
                return done(status == 0      ? QStringLiteral("Can't reach the fleet server.")
                            : said.isEmpty() ? QStringLiteral("The server answered %1.").arg(status)
                                             : said,
                            {}, 0);
            }

            if (body.value(u"where").toString() != where)
            {
                return done(QStringLiteral("This server is too old to search by a condition."), {}, 0);
            }

            QStringList ids;

            for (const QJsonValue& m : body.value(u"machines").toArray())
            {
                ids << m.toObject().value(u"id").toString();
            }

            done({}, ids, body.value(u"undetermined").toInt());
        });
}

void ConsoleCore::loadMachine(const QString& id, std::function<void(const QJsonObject&)> detail,
                              std::function<void(const QString&, const QJsonArray&)> history,
                              std::function<void()> failed)
{
    m_client->poll(QStringLiteral("/admin/machines/%1").arg(id),
                   [detail = std::move(detail), failed = std::move(failed)](int status, const QJsonObject& body)
                   {
                       status == 200 ? detail(body) : failed();
                   });

    for (const QString& metric : MachineMetrics::all())
    {
        m_client->poll(QStringLiteral("/admin/machines/%1?history=%2").arg(id, metric),
                       [history, metric](int status, const QJsonObject& body)
                       {
                           if (status == 200)
                           {
                               history(metric, body.value(u"points").toArray());
                           }
                       });
    }
}

void ConsoleCore::loadFacts(std::function<void(const QJsonArray&)> done)
{
    m_client->poll(QStringLiteral("/admin/machines?facts=1"),
                   [done = std::move(done)](int status, const QJsonObject& body)
                   {
                       if (status == 200)
                       {
                           done(body.value(u"machines").toArray());
                       }
                   });
}

// An older server has no such address: then there is no line, and nothing to say about it.
void ConsoleCore::loadComplianceHistory(const QString& rule, std::function<void(const QJsonArray&)> done)
{
    m_client->poll(QStringLiteral("/admin/compliance/history") +
                       (rule.isEmpty() ? QString() : QStringLiteral("?rule=") + rule),
                   [done = std::move(done)](int status, const QJsonObject& body)
                   {
                       if (status == 200)
                       {
                           done(body.value(u"days").toArray());
                       }
                   });
}

// Like accounts, for a person who is an admin: the server refuses the shared token.
QString ConsoleCore::whyNotForget() const
{
    const auto& who = m_session->session();
    return !who || who->shared || !who->may("admin")
               ? QStringLiteral("Sign in as an admin for that. The shared token can't.")
               : QString();
}

QString ConsoleCore::forgetQuestion(const QStringList& names)
{
    return QStringLiteral(
               "Forget %1? What it reported about itself, its tags, note and exceptions are deleted for good. Results, script output and install logs stay.\n\nTo come back it has to join the fleet again.")
        .arg(names.size() == 1 ? names.first() : QStringLiteral("%1 machines").arg(names.size()));
}

void ConsoleCore::forget(const QStringList& machines)
{
    if (const QString why = whyNotForget(); !why.isEmpty())
    {
        return showNotice(why, Tone::Neutral);
    }

    sendEach("DELETE", QStringLiteral("/admin/machines/"), machines, {}, QStringLiteral("Forgot"));
}

void ConsoleCore::vmOp(const QString& machine, fleet::VmEntry::Op op, const QStringList& vms, const QString& snapshot)
{
    fleet::VmEntry e;
    e.op = op;
    e.name = vms.join(QStringLiteral("”, “")).toStdString();
    e.snapshot = snapshot.toStdString();
    QString summary = vmSummary(e, MachinesModel::displayName(machineById(machine)));

    if (vms.size() > 1)
    {
        summary.replace(QStringLiteral("the VM “"), QStringLiteral("the VMs “"));
    }

    requestControl(vmCommand(op, vms, machine, lastSerial(), snapshot), summary,
                   QString::fromStdString(fleet::Vms::warning(e)));
}

void ConsoleCore::vmCopies(const QString& machine, const fleet::Vms& copies)
{
    if (copies.vms.empty())
    {
        return;
    }

    fleet::CommandTarget t;
    t.machines = { machine.toStdString() };
    QStringList names;

    for (const fleet::VmEntry& e : copies.vms)
    {
        names << QString::fromStdString(e.name);
    }

    const fleet::VmEntry& first = copies.vms.front();
    const QString summary =
        QStringLiteral("Copy the VM “%1” on %2 to “%3”%4.")
            .arg(QString::fromStdString(first.copyOf), MachinesModel::displayName(machineById(machine)),
                 names.join(QStringLiteral("”, “")),
                 first.start ? QStringLiteral(" and start %1")
                                   .arg(names.size() == 1 ? QStringLiteral("it") : QStringLiteral("them"))
                             : QString());
    requestControl(fleet::CommandBuilder::buildVms(copies, t, base::Time::now(), lastSerial(), 60), summary);
}

// The account that is likely to approve next: of the key used last, else of the saved one. "" when it is not known.
std::string ConsoleCore::account() const
{
    const auto last =
        m_lastKey.none() || m_lastKey.isSaved() ? keys::ApprovalKey() : keys::ApprovalKey::load(m_lastKey);
    const auto saved = keys::KeyRing::shared().approver();
    const std::string key = last.ok() ? keys::ApprovalKey::publicKeyOf(last.key)
                            : saved   ? saved->publicKey
                                      : std::string();
    const auto who = key.empty() ? std::nullopt : keys::KnownFleet::shared().holder(key);
    return who ? who->id : std::string();
}

qint64 ConsoleCore::lastSerial() const
{
    const std::string me = account();
    return std::max({ PushPlanner::highestSerial(m_client->commands(), me), m_pending->highestSerial(me), m_lastSent });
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
    m_client->poll(QStringLiteral("/admin/rules"),
                   [this](int status, const QJsonObject& body)
                   {
                       if (status == 200)
                       {
                           setRules(body.value(u"rules").toArray());
                       }
                   });
}

void ConsoleCore::setRules(const QJsonArray& rules)
{
    m_rules = rules;
    emit rulesChanged();
}

void ConsoleCore::saveRules(const QJsonArray& rules)
{
    m_client->request("PUT", QStringLiteral("/admin/rules"),
                      QJsonDocument(QJsonObject{ { "rules", rules } }).toJson(QJsonDocument::Compact),
                      [this, rules](int status, const QJsonObject& body)
                      {
                          if (status == 401 && m_session->ended())
                          {
                              m_session->rememberUnsent(QStringLiteral("Your change to the rules"),
                                                        [this, rules]
                                                        {
                                                            saveRules(rules);
                                                        });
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
                      });
}

// Who a sent command was for; nobody when it is not listed any more, so that a person has to choose.
PushTarget ConsoleCore::targetOf(const QString& command) const
{
    PushTarget t;

    for (const QJsonValue& v : m_client->commands())
    {
        if (v[u"id"].toString() != command)
        {
            continue;
        }

        const QJsonObject to = v[u"targets"].toObject();
        t.all = to.value(u"all").toBool();

        for (const QJsonValue& g : to.value(u"host_groups").toArray())
        {
            t.groups.push_back(g.toString().toStdString());
        }

        for (const QJsonValue& m : to.value(u"machines").toArray())
        {
            t.machines.push_back(m.toString().toStdString());
        }
    }

    return t;
}

void ConsoleCore::openPush(fleet::CommandAction action, const QString& product, const QStringList& machines,
                           const fleet::Packages* packages, const QString& version, const PushTarget* target)
{
    if (operatorOrSay() && m_askToSend)
    {
        m_askToSend(action, product, version, packages,
                    target ? *target : PushTarget{ false, {}, QtText::toStd(machines) });
    }
}

BuiltCommand ConsoleCore::jobCommand(fleet::JobControl::Op op, const QString& command, const QStringList& machines,
                                     qint64 lastSerial)
{
    fleet::CommandTarget t;
    t.machines = QtText::toStd(machines);
    // a pause lasts as long as its command is valid (at most a day); stop and resume make sense only soon
    const int minutes = op == fleet::JobControl::Op::Pause ? 24 * 60 : 60;
    return fleet::CommandBuilder::buildJob({ op, command.toStdString() }, t, base::Time::now(), lastSerial, minutes);
}

BuiltCommand ConsoleCore::vmCommand(fleet::VmEntry::Op op, const QStringList& vms, const QString& machine,
                                    qint64 lastSerial, const QString& snapshot)
{
    fleet::CommandTarget t;
    t.machines = { machine.toStdString() };
    return fleet::CommandBuilder::buildVmOp(op, QtText::toStd(vms), t, base::Time::now(), lastSerial, 60,
                                            snapshot.toStdString());
}

QString ConsoleCore::vmSummary(const fleet::VmEntry& e, const QString& machineName)
{
    using Op = fleet::VmEntry::Op;
    const QString vm = QString::fromStdString(e.name), snapshot = QString::fromStdString(e.snapshot);

    if (e.op == Op::Snapshot)
    {
        return QStringLiteral(
                   "Take the snapshot “%1” of the VM “%2” on %3. A running VM may stand still while its memory is saved.")
            .arg(snapshot, vm, machineName);
    }

    if (e.op == Op::Revert)
    {
        return QStringLiteral("Revert the VM “%1” on %2 to the snapshot “%3”.").arg(vm, machineName, snapshot);
    }

    if (e.op == Op::DeleteSnapshot)
    {
        return QStringLiteral(
                   "Delete the snapshot “%1” of the VM “%2” on %3. The VM must be stopped or suspended; its other snapshots stay.")
            .arg(snapshot, vm, machineName);
    }

    QString verb = QString::fromStdString(fleet::Vms::opName(e.op));
    verb[0] = verb[0].toUpper();
    return QStringLiteral("%1 the VM “%2” on %3.").arg(verb, vm, machineName);
}

QJsonObject ConsoleCore::machineById(const QString& id) const
{
    const QJsonObject m = m_client->machine(id);
    return m.isEmpty() ? QJsonObject{ { "id", id } } : m;
}

// `warning`: what is lost for good. `doubt`: why a machine may not be the one it is called.
void ConsoleCore::askWhichKey(fleet::CommandAction action, const QString& summary, const QString& warning,
                              const QString& doubt, std::function<void(const keys::KeyRef&)> then)
{
    const QString text =
        needsTwo(action) ? summary + QStringLiteral(" Needs two approvals: it waits for another person.") : summary;
    askKey(
    {
        QStringLiteral("Approve and send"), text,
        warning.isEmpty() || doubt.isEmpty() ? warning + doubt : warning + u' ' + doubt,
        QStringLiteral("Approve and send"), !warning.isEmpty()
    },
           std::move(then));
}

void ConsoleCore::askKey(const ApprovalQuestion& question, std::function<void(const keys::KeyRef&)> then)
{
    const auto answer = [this, self = QPointer(this), then = std::move(then)](const ApprovalQuestion::Approved& s)
    {
        if (!self || s.key.none())
        {
            return;
        }

        m_lastKey = s.key;
        then(s.key);
    };

    if (m_askToApprove)
    {
        m_askToApprove(question, answer);
    }
}

bool ConsoleCore::harmless(const fleet::Command& c)
{
    using VmOp = fleet::VmEntry::Op;

    if (c.allMachines || !c.hostGroups.empty() || c.machines.size() != 1)
    {
        return false;
    }

    if (c.action == fleet::CommandAction::Wake)
    {
        return true;
    }

    if (c.action == fleet::CommandAction::Job)
    {
        return c.job.op == fleet::JobControl::Op::Pause || c.job.op == fleet::JobControl::Op::Resume;
    }

    if (c.action == fleet::CommandAction::Collect)
    {
        return c.collect.names.empty() && c.collect.vms.size() == 1;
    }

    if (c.action != fleet::CommandAction::Vm || c.vms.vms.size() != 1)
    {
        return false;
    }

    const VmOp op = c.vms.vms.front().op;
    return op == VmOp::Start || op == VmOp::Resume || op == VmOp::Suspend || op == VmOp::Snapshot;
}

bool ConsoleCore::sendsAtOnce(const fleet::Command& c)
{
    auto& ring = keys::KeyRing::shared();
    return harmless(c) && !needsTwo(c.action) && ring.approver() && ring.approvalKey().ok();
}

void ConsoleCore::requestPicture(const QString& machine, const QString& vm)
{
    fleet::CommandTarget t;
    t.machines = { machine.toStdString() };
    requestControl(
        fleet::CommandBuilder::buildCollect({ {}, { vm.toStdString() } }, t, base::Time::now(), lastSerial(), 60),
        QStringLiteral("Picture the screen of the VM “%1”.").arg(vm));
}

// Always asked: it locks somebody out, or lets somebody in.
void ConsoleCore::changeAccount(const QString& machine, const fleet::AccountChange& change)
{
    fleet::CommandTarget t;
    t.machines = { machine.toStdString() };
    const QString summary =
        QStringLiteral("%1 on %2.")
            .arg(QString::fromStdString(change.describe()), MachinesModel::displayName(machineById(machine)));
    const bool lock = change.op == fleet::AccountChange::Op::Lock;
    requestControl(fleet::CommandBuilder::buildAccount(change, t, base::Time::now(), lastSerial()),
                   lock ? summary + QLatin1Char(' ') + MachineAccounts::lockNote() : summary, {}, {}, true);
}

// With the second signature its action needs, if it does.
void ConsoleCore::sendApproved(const BuiltCommand& built, const keys::KeyRef& key, PushController::Done done)
{
    const BuiltCommand ready =
        built.command && needsTwo(built.command->action) ? fleet::CommandBuilder::byTwoPeople(built) : built;
    if (ready.command)
    {
        sendCommand(*ready.command, key, std::move(done));
    }
    else
    {
        showNotice(QString::fromStdString(ready.error), Tone::Danger);
    }
}

void ConsoleCore::requestControl(const BuiltCommand& built, const QString& summary, const QString& warning,
                                 PushController::Done done, bool ask)
{
    if (!operatorOrSay())
    {
        return;
    }

    if (!built.command)
    {
        showNotice(QString::fromStdString(built.error), Tone::Danger);
        return;
    }

    const bool wakes =
        built.command->action == fleet::CommandAction::Wake; // what it names is who sends, and any of them may
    const QString doubt = wakes ? QString() : m_joinDesk->doubts(built.command->machines);

    if (!ask && warning.isEmpty() && doubt.isEmpty() && sendsAtOnce(*built.command))
    {
        return sendAtOnce(*built.command, summary, std::move(done));
    }

    askWhichKey(built.command->action, summary, warning, doubt,
                [this, built, done = std::move(done)](const keys::KeyRef& key)
                {
                    sendApproved(built, key, done);
                });
}

void ConsoleCore::controlJobs(fleet::JobControl::Op op, const QList<QJsonObject>& jobs)
{
    using Op = fleet::JobControl::Op;

    if (jobs.isEmpty())
    {
        return;
    }

    const auto timed = std::count_if(jobs.begin(), jobs.end(), &JobControls::scheduled);
    const QString later =
        op != Op::Pause ? QString()
        : timed == 0    ? QStringLiteral(" It goes on by itself after 24 hours, or when you resume it.")
        : timed == jobs.size()
            ? QStringLiteral(" It stays paused until you resume it.")
            : QStringLiteral(
                  " Schedules stay paused until you resume them. The rest goes on by itself after 24 hours.");
    std::map<QString, QStringList> machines; // one command controls one command's work, on any of its machines
    QStringList lines;

    for (const QJsonObject& j : jobs)
    {
        const QString command = j.value(u"command").toString(), machine = j.value(u"machine").toString();
        machines[command] << machine;
        lines << QStringLiteral("%1 (%2) on %3")
                     .arg(m_scriptNames.describeJob(j), command, MachinesModel::displayName(machineById(machine)));
    }

    if (jobs.size() == 1)
    {
        const auto& [command, on] = *machines.begin();
        return requestControl(jobCommand(op, command, on, lastSerial()),
                              QStringLiteral("%1 “%2” (%3) on %4.%5")
                                  .arg(JobControls::opText(op), m_scriptNames.describeJob(jobs.first()), command,
                                       MachinesModel::displayName(machineById(on.first())), later));
    }

    if (machines.size() == 1 && timed == jobs.size())
    { // one schedule: how many machines says more than their names
        const auto& [command, on] = *machines.begin();
        return requestControl(jobCommand(op, command, on, lastSerial()),
                              QStringLiteral("%1 the schedule “%2” on %3 machines.%4")
                                  .arg(JobControls::opText(op), m_scriptNames.describeJob(jobs.first()))
                                  .arg(on.size())
                                  .arg(later),
                              {}, {}, true);
    }

    if (!operatorOrSay())
    {
        return;
    }

    std::vector<fleet::Command> commands;
    qint64 last = lastSerial();
    std::vector<std::string> all;

    for (const QJsonObject& j : jobs)
    {
        if (std::string id = j.value(u"machine").toString().toStdString();
            std::find(all.begin(), all.end(), id) == all.end())
        {
            all.push_back(std::move(id));
        }
    }

    for (const auto& [command, on] : machines)
    {
        BuiltCommand built = jobCommand(op, command, on, last);

        if (needsTwo(fleet::CommandAction::Job))
        {
            built = fleet::CommandBuilder::byTwoPeople(built);
        }

        if (!built.command)
        {
            return showNotice(QString::fromStdString(built.error), Tone::Danger);
        }

        last = built.command->serial;
        commands.push_back(*built.command);
    }

    askWhichKey(fleet::CommandAction::Job,
                QStringLiteral("%1 %2 jobs:\n%3%4")
                    .arg(JobControls::opText(op))
                    .arg(jobs.size())
                    .arg(lines.join(u'\n'), later.isEmpty() ? later : u'\n' + later.trimmed()),
                {}, m_joinDesk->doubts(all),
                [this, commands = std::move(commands)](const keys::KeyRef& key)
                {
                    sendInTurn(commands, key);
                });
}

void ConsoleCore::sendInTurn(std::vector<fleet::Command> commands, const keys::KeyRef& key, PushController::Done done)
{
    if (commands.empty())
    {
        return;
    }

    const fleet::Command first = commands.front();
    commands.erase(commands.begin());
    m_lastSent = std::max<qint64>(m_lastSent, commands.empty() ? 0 : commands.back().serial); // theirs are taken
    sendCommand(first, key,
                [this, rest = std::move(commands), key, done = std::move(done)](bool ok, const QString& message)
                {
                    if (ok && rest.empty() && done)
                    {
                        return done(ok, message);
                    }

                    if (ok)
                    {
                        return sendInTurn(rest, key, done);
                    }

                    if (!rest.empty())
                    {
                        showNotice(QStringLiteral("%1 %2 more were not sent.").arg(message).arg(rest.size()),
                                   Tone::Danger);
                    }
                });
}

void ConsoleCore::sendAtOnce(const fleet::Command& command, const QString& summary, PushController::Done done)
{
    if (m_onTheWay.contains(summary))
    {
        return;
    }

    m_onTheWay.insert(summary);
    sendCommand(command, keys::KeyRef::saved(),
                [this, summary, done = std::move(done)](bool ok, const QString& message)
                {
                    m_onTheWay.remove(summary);

                    if (done)
                    {
                        return done(ok, message);
                    }

                    if (ok)
                    {
                        showNotice(summary + u' ' + message,
                                   Tone::Success); // nothing was asked, so this says what was done
                    }
                });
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
                                                      QString::fromStdString(m_lastKey.path()));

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

void ConsoleCore::sendCommand(const fleet::Command& given, const keys::KeyRef& key, PushController::Done done,
                              const PrivateScripts::To& to)
{
    const auto approver = keys::ApprovalKey::load(key);
    std::string why;
    const auto stamped =
        approver.ok() ? PushController::stamp(m_client, given, keys::ApprovalKey::publicKeyOf(approver.key), &why)
                      : std::nullopt;

    if (!stamped)
    {
        const QString text = QString::fromStdString(approver.ok() ? why : approver.error);
        showNotice(text, Tone::Danger);

        if (done)
        {
            done(false, text);
        }

        return;
    }

    const fleet::Command command = *stamped;
    m_lastSent = std::max<qint64>(m_lastSent, command.serial);
    const bool script = command.action == fleet::CommandAction::RunScript;
    const BuiltCommand out = script ? m_private->seal(command, key, to) : BuiltCommand{ command, {} };

    if (!out.command)
    { // never in clear instead
        const QString why = QStringLiteral("Not sent. %1").arg(QString::fromStdString(out.error));
        showNotice(why, Tone::Danger);

        if (done)
        {
            done(false, why);
        }

        return;
    }

    PushController::send(m_client, *out.command, key,
                         [this, script, id = QString::fromStdString(command.id), command, key, to,
                          done = std::move(done)](bool ok, const QString& message)
                         {
                             if (!ok && m_session->ended())
                             {
                                 m_session->rememberUnsent(QStringLiteral("Your command"),
                                                           [this, command, key, done, to]
                                                           {
                                                               sendCommand(command, key, done, to);
                                                           });
                             }

                             if (ok && script)
                             {
                                 m_approvedScripts.remember(id, command.script);
                             }

                             if (ok)
                             {
                                 m_drafts->sent(command);
                             }

                             showNotice(message, ok ? Tone::Success : Tone::Danger);

                             if (done)
                             {
                                 done(ok, message);
                             }

                             if (ok && !command.needsTwo && hasResults(command))
                             {
                                 emit answersExpected(id);
                             }
                         });
}

bool ConsoleCore::hasResults(const fleet::Command& c)
{
    using A = fleet::CommandAction;
    static const QSet<A> others{ A::Job, A::Terminal, A::Desktop, A::Manage, A::Wake };
    return !others.contains(c.action);
}

void ConsoleCore::saveCsv(const QString& path, const std::string& csv)
{
    std::string why;
    const bool ok = base::Fs::writeFileAtomic(path.toStdString(), csv, base::Fs::Access::Private, &why);
    showNotice(ok ? QStringLiteral("Saved to %1, readable only by you.").arg(path)
                  : QStringLiteral("Couldn't save it: %1.").arg(QString::fromStdString(why)),
               ok ? Tone::Success : Tone::Danger);
}

void ConsoleCore::send(const QByteArray& method, const QString& path, const QJsonObject& body, const QString& done)
{
    m_client->request(method, path, body.isEmpty() ? QByteArray() : QJsonDocument(body).toJson(QJsonDocument::Compact),
                      [this, done](int status, const QJsonObject& answer)
                      {
                          if (status != 200)
                          {
                              return showNotice(refusal(status, answer), Tone::Danger);
                          }

                          showNotice(done, Tone::Success);
                          m_client->refresh();
                          emit machinesTouched();
                      });
}

QString ConsoleCore::refusal(int status, const QJsonObject& answer)
{
    return ServerReason::text(status, answer.value(u"message").toString());
}

void ConsoleCore::sendEach(const QByteArray& method, const QString& path, const QStringList& machines,
                           const QJsonObject& body, const QString& verb, const QString& after)
{
    struct Tally
    {
        qsizetype waiting;
        QStringList done, refused;
    };

    const auto tally = std::make_shared<Tally>(Tally
    {
        machines.size(),
        {},
        {}
    });
    const auto finish = [this, tally, all = machines.size(), verb, after]
    {
        const qsizetype n = tally->done.size();
        const QString what = all == 1   ? tally->done.value(0)
                             : n == all ? QStringLiteral("%1 machines").arg(n)
                                        : QStringLiteral("%1 of %2").arg(n).arg(all);
        QStringList text = n > 0 ? QStringList{ verb + u' ' + what + after + u'.' } : QStringList();
        text += tally->refused.mid(0, 3);

        if (tally->refused.size() > 3)
        {
            text << QStringLiteral("And %1 more.").arg(tally->refused.size() - 3);
        }

        showNotice(text.join(u' '), tally->refused.isEmpty() ? Tone::Success : Tone::Danger);
        m_client->refresh();
        emit machinesTouched();
    };

    for (const QString& id : machines)
    {
        m_client->request(
            method, path + id, body.isEmpty() ? QByteArray() : QJsonDocument(body).toJson(QJsonDocument::Compact),
            [tally, finish, name = MachinesModel::displayName(machineById(id))](int status, const QJsonObject& answer)
            {
                if (status == 200)
                {
                    tally->done << name;
                }
                else
                {
                    tally->refused << name + QStringLiteral(": ") + refusal(status, answer);
                }

                if (--tally->waiting == 0)
                {
                    finish();
                }
            });
    }
}

void ConsoleCore::askHowToWake(const QStringList& ids)
{
    if (!operatorOrSay())
    {
        return;
    }

    m_client->request("GET", QStringLiteral("/admin/wake?machines=") + ids.join(u','), {},
                      [this](int status, const QJsonObject& body)
                      {
                          if (status != 200)
                          {
                              return showNotice(refusal(status, body), Tone::Danger);
                          }

                          fleet::WakePlan plan;

                          const auto answer =
                              base::Json::parse(QJsonDocument(body).toJson(QJsonDocument::Compact).toStdString());
                          if (!answer || !fleet::WakePlan::read(*answer, &plan))
                          {
                              return showNotice(QStringLiteral("The server's answer makes no sense."), Tone::Danger);
                          }

                          wake(plan);
                      });
}

// One approved command for each network, and one question for all of them. Nothing answers a wake packet, so what follows is
// waiting for the machines to report.
void ConsoleCore::wake(const fleet::WakePlan& plan)
{
    QStringList lines, missing, everyone;

    for (const auto& m : plan.missing)
    {
        missing << QString::fromStdString(m.name + " " + m.why + ".");
    }

    if (plan.sends.empty())
    {
        return showNotice(missing.join(u' '), Tone::Warning);
    }

    qint64 last = lastSerial();
    std::size_t woken = 0; // a wake command names the machine that sends, not those it wakes
    std::vector<fleet::Command> commands;

    for (const auto& s : plan.sends)
    {
        woken += s.machines.size();
        QStringList names;

        for (const std::string& id : s.machines)
        {
            names << MachinesModel::displayName(machineById(QString::fromStdString(id)));
        }

        fleet::CommandTarget t;
        t.machines = { s.sender };
        BuiltCommand built = fleet::CommandBuilder::buildWake(s.wake, t, base::Time::now(), last);

        if (built.command && plan.sends.size() > 1 && needsTwo(fleet::CommandAction::Wake))
        {
            built = fleet::CommandBuilder::byTwoPeople(built);
        }

        if (!built.command)
        {
            return showNotice(QString::fromStdString(built.error), Tone::Danger);
        }

        last = built.command->serial;
        commands.push_back(*built.command);
        lines << QStringLiteral("Wake %1 through %2.")
                     .arg(names.join(QStringLiteral(", ")), QString::fromStdString(s.senderName));
        everyone << names;
    }

    everyone.removeDuplicates(); // one with two network cards
    const PushController::Done done = [this, everyone](bool ok, const QString& message)
    {
        if (ok)
        {
            showNotice(QStringLiteral("%1 Waiting for %2 to report.").arg(message, everyone.join(QStringLiteral(", "))),
                       Tone::Success);
        }
    };

    if (commands.size() == 1)
    {
        return requestControl({ commands.front(), {} }, (lines + missing).join(u' '), {}, done, woken > 1);
    }

    if (woken == 1 && sendsAtOnce(commands.front()))
    {
        return sendInTurn(std::move(commands), keys::KeyRef::saved(), done);
    }

    askWhichKey(fleet::CommandAction::Wake, (lines + missing).join(u'\n'), {}, {},
                [this, commands = std::move(commands), done](const keys::KeyRef& key)
                {
                    sendInTurn(commands, key, done);
                });
}

void ConsoleCore::runFix(const QString& rule, const QStringList& machines)
{
    if (!operatorOrSay())
    {
        return;
    }

    for (const QJsonValue& v : m_rules)
    {
        const QJsonObject r = v.toObject();

        if (r.value(u"id").toString() != rule)
        {
            continue;
        }

        std::string why;
        const auto fix = fleet::RuleParser::fixFromJson(QtJson::fromQt(r.value(u"fix")), &why);

        if (!fix)
        {
            return showNotice(QStringLiteral("That fix can't be used: %1.").arg(QString::fromStdString(why)),
                              Tone::Danger);
        }

        if (fix->packages)
        {
            return openPush(fleet::CommandAction::Packages, {}, machines, &*fix->packages);
        }

        return m_desk->openFix(r.value(u"title").toString(), *fix, machines);
    }

    showNotice(QStringLiteral("That rule no longer exists."), Tone::Danger);
}

} // namespace updraft::fleet_ui
