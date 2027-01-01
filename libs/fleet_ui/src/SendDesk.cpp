#include "updraft/fleet_ui/SendDesk.h"

#include "updraft/console_core/ConsoleCore.h"

#include "Period.h"
#include "send/ParcelPost.h"
#include "updraft/console_core/CommandSender.h"
#include "updraft/console_core/JoinDesk.h"
#include "updraft/console_core/ResultsDesk.h"
#include "updraft/console_core/ServerCalls.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/Rights.h"
#include "updraft/fleet_forms/ActionForm.h"
#include "updraft/fleet_forms/BootProfilesForm.h"
#include "updraft/fleet_forms/CollectForm.h"
#include "updraft/fleet_forms/FetchForm.h"
#include "updraft/fleet_forms/FileForm.h"
#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_forms/MessageForm.h"
#include "updraft/fleet_forms/PackagesForm.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/VmListForm.h"
#include "updraft/fleet_ui/LocalAccountForm.h"
#include "updraft/fleet_ui/RunRules.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/sealed_script/ScriptSealer.h"
#include "updraft/session_ui/MachineLimits.h"

#include <QCoreApplication>
#include <QScopedValueRollback>
#include <QSet>

#include <algorithm>
#include <iterator>

namespace updraft::fleet_ui
{

using fleet::CommandAction;

namespace
{

const Period kPeriods[] =
{
    {
        60,
        QT_TRANSLATE_NOOP("SendDesk", "1 hour")
    },
    {
        24 * 60,
        QT_TRANSLATE_NOOP("SendDesk", "24 hours")
    },
    {
        7 * 24 * 60,
        QT_TRANSLATE_NOOP("SendDesk", "7 days")
    }
};

}

SendDesk::SendDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_post(std::make_unique<ParcelPost>(core->client()))
{
    auto* plain = new ActionForm(this);
    const char* updates = QT_TR_NOOP("Updates");
    const char* machine = QT_TR_NOOP("Machine");
    const char* provisioning = QT_TR_NOOP("Provisioning");

    addForm(plain,
    {
        { CommandAction::Install, plain, updates, QT_TR_NOOP("Install a version") },
        { CommandAction::Rollback, plain, updates, QT_TR_NOOP("Roll back") },
        { CommandAction::Uninstall, plain, updates, QT_TR_NOOP("Remove a product") },
        { CommandAction::CheckNow, plain, updates, QT_TR_NOOP("Check for updates") },
        { CommandAction::Pause, plain, updates, QT_TR_NOOP("Pause updates") },
        { CommandAction::Resume, plain, updates, QT_TR_NOOP("Resume updates") },
        { CommandAction::Restart, plain, machine, QT_TR_NOOP("Restart") }
    });

    auto* packages = new PackagesForm(this);

    addForm(packages, { { CommandAction::Packages, packages, machine, QT_TR_NOOP("Packages and OS updates") } });

    auto* message = new MessageForm(this);

    addForm(message, { { CommandAction::Message, message, machine, QT_TR_NOOP("Show a message") } });

    auto* account = new LocalAccountForm(this);

    addForm(account, { { CommandAction::LocalAccount, account, machine, QT_TR_NOOP("Lock or change an account") } });

    auto* collect = new CollectForm(this);

    addForm(collect, { { CommandAction::Collect, collect, machine, QT_TR_NOOP("Collect files") } });

    auto* files = new FileForm(this);

    addForm(files, { { CommandAction::FileJob, files, machine, QT_TR_NOOP("Files") } });

    auto* fetch = new FetchForm(this);

    addForm(fetch, { { CommandAction::Fetch, fetch, provisioning, QT_TR_NOOP("Download a file") } });

    auto* profiles = new BootProfilesForm(this);

    addForm(profiles, { { CommandAction::Netboot, profiles, provisioning, QT_TR_NOOP("Network boot") } });

    auto* vms = new VmListForm(this);

    addForm(vms, { { CommandAction::Vm, vms, provisioning, QT_TR_NOOP("Virtual machines") } });
    m_form = plain;
    connect(&m_target, &TargetModel::changed, this, &SendDesk::edited);
    connect(m_post.get(), &ParcelPost::progressed, this, &SendDesk::progressed);
    connect(m_core->privateScripts(), &PrivateScripts::changed, this, &SendDesk::changed);
    connect(&m_key, &packager_ui::KeyModel::changed, this, &SendDesk::edited);
    connect(m_core->fleetTrust(), &FleetTrust::changed, this, &SendDesk::changed);
    connect(m_core->joinDesk(), &JoinDesk::changed, this, &SendDesk::changed);
}

SendDesk::~SendDesk() = default;

void SendDesk::addForm(SendForm* form, const QList<Kind>& kinds)
{
    m_forms << form;
    m_kinds << kinds;

    auto onChanged = [this, form]
    {
        if (form == m_form)
        {
            edited();
        }
    };

    connect(form, &SendForm::changed, this, std::move(onChanged));
}

void SendDesk::begin(const Request& r)
{
    if (m_open)
    {
        return emit asked(); // what is filled in stays; from here on nothing counts as an edit until it is all there
    }

    for (SendForm* f : std::as_const(m_forms))
    {
        f->begin();
    }

    know(m_core->client()->machines());
    choose(r.action);

    if (auto* form = qobject_cast<ActionForm*>(m_form))
    {
        if (!r.product.isEmpty())
        {
            form->setProduct(r.product);
        }

        form->setVersion(r.version);
    }

    if (auto* form = qobject_cast<PackagesForm*>(m_form); form && r.packages)
    {
        form->use(*r.packages);
    }

    if (auto* form = qobject_cast<FileForm*>(m_form); form && r.files)
    {
        form->use(*r.files);
    }

    m_target.choose(r.target);
    m_key.begin();
    m_step = What;
    m_period = -1;
    m_second = m_understood = m_leaveOut = false;
    m_counted.clear();
    m_problem.clear();
    m_open = true;
    m_core->privateScripts()->refresh();
    emit changed();
    emit asked();

    auto config = [this, self = QPointer(this), round = ++m_round](const QJsonArray& machines)
    {
        if (self && m_open && round == m_round)
        {
            know(machines);
        }
    };

    m_core->calls()->loadFacts(std::move(config));
}

// The list the console polls does not say what machines report about themselves; that comes a moment later, for the
// choices. Nobody edited anything by that, so what was said of the last attempt stays.
void SendDesk::know(const QJsonArray& machines)
{
    const QScopedValueRollback learning(m_learning, true);

    m_machines = machines;

    for (SendForm* f : std::as_const(m_forms))
    {
        f->setMachines(machines);
        f->setCommands(m_core->client()->commands());
    }

    m_target.setMachines(machines);
}

// What was agreed to was agreed to for exactly this: another target or another loss is asked about again.
void SendDesk::edited()
{
    if (!m_open)
    {
        return;
    }

    if (m_understood && losses() != m_lost)
    {
        m_understood = false;
    }

    if (!m_learning)
    {
        m_problem.clear();
    }

    emit changed();
}

QVariantList SendDesk::actions() const
{
    QVariantList out;

    for (const Kind& k : m_kinds)
    {
        out << QVariantMap
        {
            {
                "key",
                QString::fromStdString(fleet::CommandCodec::actionName(k.action))
            },
            {
                "group",
                tr(k.group)
            },
            {
                "text",
                tr(k.text)
            }
        };
    }

    return out;
}

QStringList SendDesk::actionWhys() const
{
    const QJsonArray machines = meant();
    QStringList out;

    for (const Kind& k : m_kinds)
    {
        out << impossible(k.action, machines);
    }

    return out;
}

QJsonArray SendDesk::meant() const
{
    if (m_target.target().isEmpty())
    {
        return {};
    }

    const PushPlan everyone = PushPlanner::plan(m_machines, CommandAction::CheckNow, {}, {}, m_target.target());
    const QSet<QString> ids = QSet<QString>(everyone.receive.begin(), everyone.receive.end())
                                  .unite(QSet<QString>(everyone.waiting.begin(), everyone.waiting.end()));
    QJsonArray out;

    for (const QJsonValue& v : m_machines)
    {
        if (ids.contains(v[u"id"].toString()))
        {
            out.append(v);
        }
    }

    return out;
}

QString SendDesk::impossible(CommandAction a, const QJsonArray& machines)
{
    QString why;

    for (const QJsonValue& v : machines)
    {
        why = MachineLimits::why(v.toObject(), a);

        if (why.isEmpty())
        {
            return {};
        }
    }

    return why;
}

QString SendDesk::action() const
{
    return QString::fromStdString(fleet::CommandCodec::actionName(m_form->action()));
}

void SendDesk::setAction(const QString& key)
{
    if (const auto action = fleet::CommandCodec::actionFromName(key.toStdString()))
    {
        choose(*action);
    }
}

void SendDesk::choose(CommandAction a)
{
    for (const Kind& k : m_kinds)
    {
        if (k.action != a)
        {
            continue;
        }

        m_form = k.form;
        m_understood = false;
        m_form->setAction(a); // says that it changed
        return;
    }
}

PushPlan SendDesk::plan() const
{
    PushPlan known = PushPlanner::plan(m_machines, CommandAction::CheckNow, {}, {},
                                       m_target.target()); // who is meant, whatever it does

    for (const QJsonValue& v : m_machines)
    {
        const QJsonObject object = v.toObject();
        const QString id = object.value(u"id").toString();

        if (!known.receive.contains(id) && !known.waiting.contains(id))
        {
            continue;
        }

        const QString limit = MachineLimits::why(object, m_form->action());
        const QString why = limit.isEmpty() ? m_form->refusal(object) : limit;

        if (why.isEmpty())
        {
            continue;
        }

        known.receive.removeAll(id);
        known.waiting.removeAll(id);
        known.skipped.append({ id, MachinesModel::displayName(object), why });
    }

    return known;
}

QString SendDesk::reach() const
{
    if (m_target.target().isEmpty())
    {
        return {};
    }

    const PushPlan pushPlan = plan();

    if (pushPlan.matched() == 0)
    {
        return tr("No machine matches.");
    }

    QStringList parts
    {
        pushPlan.receive.size() == 1 ? tr("1 machine will receive it")
                                     : tr("%1 machines will receive it").arg(pushPlan.receive.size())
    };

    if (!pushPlan.waiting.isEmpty())
    {
        parts << tr("%1 offline, only if back in time").arg(pushPlan.waiting.size());
    }

    if (!pushPlan.skipped.isEmpty())
    {
        parts << tr("%1 won't do it").arg(pushPlan.skipped.size());
    }

    return parts.join(QStringLiteral("; "));
}

QVariantList SendDesk::refusals() const
{
    QVariantList out;

    for (const auto& s : plan().skipped)
    {
        out << QVariantMap
        {
            {
                "machine",
                s.name
            },
            {
                "why",
                s.reason
            }
        };
    }

    return out;
}

QString SendDesk::about() const
{
    const QString approvedHere =
        tr("The command is signed here with your key. The server only relays it; machines verify the signature first.");

    return m_form->takenBy().isEmpty() ? approvedHere : m_form->takenBy() + QStringLiteral("\n\n") + approvedHere;
}

int SendDesk::mustCount() const
{
    const PushTarget target = m_target.target();
    const int n = plan().matched();

    return !target.isEmpty() && RunRules::needsNumber(target, n) ? n : 0;
}

QStringList SendDesk::periods() const
{
    QStringList out;

    for (const Period& p : kPeriods)
    {
        out << QCoreApplication::translate("SendDesk", p.text);
    }

    return out;
}

void SendDesk::setUnderstood(bool on)
{
    m_understood = on;
    m_lost = losses();
    emit changed();
}

void SendDesk::setCounted(const QString& n)
{
    m_counted = n.trimmed();
    emit changed();
}

// What was chosen for something harmless does not go on for something that loses data.
int SendDesk::period() const
{
    if (m_period >= 0 && m_periodFor == m_form->validMinutes())
    {
        return m_period;
    }

    const auto matches = [this](const Period& p)
    {
        return p.minutes >= m_form->validMinutes();
    };

    const auto it = std::find_if(std::begin(kPeriods), std::end(kPeriods), matches);

    return it == std::end(kPeriods) ? int(std::size(kPeriods)) - 1 : int(it - std::begin(kPeriods));
}

void SendDesk::setPeriod(int i)
{
    if (i < 0 || i >= int(std::size(kPeriods)))
    {
        return;
    }

    m_period = i;
    m_periodFor = m_form->validMinutes();
    emit changed();
}

void SendDesk::setSecond(bool on)
{
    m_second = on;
    emit changed();
}

void SendDesk::setShowResults(bool on)
{
    m_showResults = on;
    emit changed();
}

QString SendDesk::verb() const
{
    return m_step != Review ? tr("Continue") : second() ? tr("Approve first") : tr("Approve and send");
}

QString SendDesk::whyNotApprove() const
{
    if (!losses().isEmpty() && !m_understood)
    {
        return tr("Tick that you understand what is lost.");
    }

    if (const int n = mustCount(); n > 0 && m_counted != QString::number(n))
    {
        return tr("Type the number of machines.");
    }

    return m_key.ready() ? QString() : tr("Choose the approval key.");
}

PrivateScripts::Offer SendDesk::offer(bool leaveOut) const
{
    return m_form->isPrivate() && !m_target.target().isEmpty()
               ? m_core->privateScripts()->offer(m_target.target(), leaveOut)
               : PrivateScripts::Offer();
}

QString SendDesk::missed() const
{
    return offer(false).problem;
}

bool SendDesk::canLeaveOut() const
{
    const PrivateScripts::Offer those = offer(true);

    return those.ready > 0 && those.left > 0;
}

void SendDesk::setLeaveOut(bool on)
{
    m_leaveOut = on;
    emit changed();
}

QString SendDesk::whyNotPrivate() const
{
    constexpr int most = int(sealed_script::ScriptSealer::kMaxMachines);
    const PrivateScripts::Offer those = offer(m_leaveOut);

    return those.ready > most ? tr("It can go to %1 machines at once, these are %2.").arg(most).arg(those.ready)
                              : those.problem;
}

bool SendDesk::sending() const
{
    return m_post->busy();
}

double SendDesk::sent() const
{
    return m_post->progress();
}

void SendDesk::stopSending()
{
    m_post->stop();
    emit changed();
}

QString SendDesk::whyNotLeave(int step) const
{
    if (sending())
    {
        return tr("The files are on their way to the server.");
    }

    if (const QString why = impossible(m_form->action(), meant()); !why.isEmpty())
    {
        return why;
    }

    if (step == What)
    {
        return m_form->problem();
    }

    if (const QString why = m_target.target().isEmpty() ? QString() : whyNotPrivate(); !why.isEmpty())
    {
        return why;
    }

    if (step == Review)
    {
        return whyNotApprove();
    }

    if (!m_target.target().isEmpty())
    {
        return plan().matched() == 0 ? tr("No machine matches.") : QString();
    }

    return m_target.kind() == TargetModel::Groups   ? tr("Tick a group.")
           : m_target.kind() == TargetModel::Chosen ? tr("Tick a machine.")
                                                    : tr("Choose who it is for.");
}

QString SendDesk::whyNot() const
{
    return whyNotLeave(m_step);
}

void SendDesk::goTo(int step)
{
    if (step < What || step > Review || sending())
    {
        return;
    }

    for (int s = What; s < step; ++s)
    {
        if (!leaves(s))
        {
            return;
        }
    }

    m_step = step;
    m_problem.clear();
    emit changed();
}

// Whom it is for is not asked again when that was chosen before it was opened: the review names them.
void SendDesk::next()
{
    if (!m_open || !whyNot().isEmpty())
    {
        return;
    }

    if (m_step == Review)
    {
        return send();
    }

    goTo(m_step == What && leaves(For) ? Review : m_step + 1);
}

void SendDesk::back()
{
    if (m_step > What)
    {
        goTo(m_step - 1);
    }
}

// The names in the review are the server's word until somebody vouched for them.
QStringList SendDesk::cautions() const
{
    QStringList out = m_form->cautions();

    const fleet::CommandTarget to = m_target.target();
    if (const QString doubt = to.all ? QString() : m_core->joinDesk()->doubts(to.machines); !doubt.isEmpty())
    {
        out.prepend(doubt);
    }

    return out;
}

void SendDesk::close()
{
    m_post->stop();
    m_open = false;
}

BuiltCommand SendDesk::build(const std::optional<SendForm::Parcel>& parcel) const
{
    SendForm::Order order
    {
        m_target.target(),
        QDateTime::currentDateTimeUtc(),
        m_core->sender()->lastSerial(),
        kPeriods[period()].minutes,
        parcel
    };

    const auto key = keys::ApprovalKey::load(m_key.key());

    if (!key.ok())
    {
        return { std::nullopt, key.error };
    }

    const Trust& trust = m_core->fleetTrust()->trust(); // without a file in it, sending says what is missing
    BuiltCommand built = m_form->build(order);

    if (!built.command)
    {
        return built;
    }

    const std::string why =
        trust.file() ? fleet::Rights::approvalProblem(trust, m_form->action(),
                                                      KeyFingerprint::of(keys::ApprovalKey::publicKeyOf(key.key)),
                                                      second(), built.command->unusuallyLong())
                     : std::string();
    if (!why.empty())
    {
        return { std::nullopt, why };
    }

    return second() ? fleet::CommandBuilder::byTwoPeople(std::move(built)) : built;
}

void SendDesk::send()
{
    if (!m_core->operatorOrSay())
    {
        return; // the role may have changed while this was open
    }

    const BuiltCommand built = build();

    if (!built.command)
    {
        m_key.offerOther();
        return refuse(QString::fromStdString(built.error));
    }

    return m_form->leaves().isEmpty() ? sendIt(built) : leaveFirst();
}

void SendDesk::refuse(const QString& why)
{
    m_problem = why;
    emit changed();
}

// What is approved stays as it is until the files are there: nothing in the sheet can be changed meanwhile.
void SendDesk::leaveFirst()
{
    const auto done = [this](const std::optional<SendForm::Parcel>& parcel, const QString& why)
    {
        const BuiltCommand built = parcel ? build(parcel) : BuiltCommand{ std::nullopt, why.toStdString() };

        built.command ? sendIt(built) : refuse(tr("Not sent: %1").arg(QString::fromStdString(built.error)));
    };

    m_problem.clear();
    m_post->leave(m_form->leaves(), done);
    emit changed();
}

void SendDesk::sendIt(const BuiltCommand& built)
{
    const keys::KeyRef key = m_key.key();

    if (const QString unsaved = m_key.accepted(); !unsaved.isEmpty())
    {
        m_core->showNotice(unsaved, ui_style::Tone::Warning);
    }

    PrivateScripts::To to;

    if (m_form->isPrivate())
    {
        to = { m_leaveOut, offer(m_leaveOut).ids };
    }

    m_open = false;
    emit finished();

    const QString id = QString::fromStdString(built.command->id);

    const auto openResults = [core = QPointer(m_core), id, show = m_showResults && !second()](bool ok, const QString&)
    {
        if (core && ok && show)
        {
            core->resultsDesk()->open({ id });
        }
    };

    m_core->sender()->sendCommand(*built.command, key, openResults, to);
}

bool SendDesk::secondNeeded() const
{
    return m_core->sender()->needsTwo(m_form->action());
}

} // namespace updraft::fleet_ui
