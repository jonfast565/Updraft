#include "updraft/console_core/ScriptDesk.h"

#include "updraft/base/Time.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandTarget.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/rollout/PlanCodec.h"
#include "updraft/script_text/ScriptLanguageDef.h"
#include "updraft/script_text/ScriptLanguages.h"
#include "updraft/script_text/ScriptLint.h"

namespace updraft::fleet_ui
{

using Answer = ScriptDesk::Confirmation::Answer;
using ui_style::Tone;

ScriptDesk::ScriptDesk(QtFleetClient* client, Console console, const QString& draftsDir, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_console(std::move(console)),
      m_draftsDir(draftsDir)
{}

void ScriptDesk::open(const QStringList& machines)
{
    if (Editor* editor = m_editor ? m_editor() : nullptr)
    {
        editor->show(machines);
    }
}

void ScriptDesk::openText(const Text& text, const QStringList& machines)
{
    if (text.body.isEmpty())
    {
        return;
    }

    if (Editor* editor = m_editor ? m_editor() : nullptr)
    {
        editor->openText(text, machines);
    }
}

QString ScriptDesk::originOf(const QString& command, ScriptOrigin::Source source)
{
    const QString origin = QStringLiteral("From the Scripts page (%1). %2").arg(command, ScriptOrigin::text(source));

    return source == ScriptOrigin::Source::Server
               ? origin +
                     QStringLiteral(" Its arguments and checks are the server's copy too: read them before you run it.")
               : origin;
}

void ScriptDesk::openFix(const QString& rule, const fleet::RuleFix& fix, const QStringList& machines)
{
    openText(
    {
        QString::fromStdString(fix.interpreter),
        QByteArray::fromStdString(fix.script),
        QStringLiteral("Fix for “%1”, the server's copy. Read it before you run it.").arg(rule),
        {}
    },
             machines);
}

qint64 ScriptDesk::nextFloor() const
{
    return qMax(m_serial, m_console.lastSerial ? m_console.lastSerial() : 0);
}

void ScriptDesk::say(const From& from, const QString& text, Tone tone)
{
    if (const auto held = from.lock())
    {
        held->say(text, tone);
    }
    else
    {
        m_console.notice(text, tone); // it is not in the editor, or its tab was closed meanwhile
    }
}

// The request is a copy taken now: what is confirmed is what is approved, whatever is typed meanwhile.
void ScriptDesk::run(Seat& seat, bool again)
{
    if (again && !seat.m_target)
    {
        return;
    }

    if (m_sending)
    {
        return seat.say(QStringLiteral("Another script is being sent. Try again in a moment."), Tone::Neutral);
    }

    QString why;
    auto answer = seat.request(&why);

    if (!answer)
    {
        m_console.notice(why, Tone::Danger);
        seat.say(why, Tone::Danger);
        return;
    }

    if (again)
    {
        answer->target = *seat.m_target;
    }

    const auto trial = PushPlanner::buildScript(answer->script, answer->target, QDateTime::currentDateTimeUtc(),
                                                nextFloor(), answer->validMinutes);
    if (!trial.command)
    {
        why = QString::fromStdString(trial.error);
        m_console.notice(why, Tone::Danger);
        seat.say(why, Tone::Danger);
        return;
    }

    if (again && atOnce(seat, *answer))
    {
        send(seat.m_self, *answer, m_console.lastKey(), seat.m_to);
        return;
    }

    ask(seat.m_self, *answer);
}

void ScriptDesk::offer(const ScriptRunRequest& r)
{
    if (!m_sending)
    {
        ask({}, r);
    }
}

bool ScriptDesk::againAsks(const Seat& seat) const
{
    QString why;
    auto answer = seat.m_target ? seat.request(&why) : std::nullopt;

    if (!answer)
    {
        return true;
    }

    answer->target = *seat.m_target;
    return !atOnce(seat, *answer);
}

void ScriptDesk::ask(const From& from, const ScriptRunRequest& r)
{
    std::vector<std::string> platforms;

    for (const QString& p : ScriptReach::platforms(m_client->machines(), r.target))
    {
        platforms.push_back(p.toStdString());
    }

    if (!m_askRun)
    {
        return;
    }

    const Question question
    {
        r,
        ScriptReach::of(m_client->machines(), r.target, QString::fromStdString(r.script.interpreter)),
        fleet::ScriptLint::check(r.script.interpreter, r.script.body, platforms),
        canStage()
    };

    auto onRunAnswered = [self = QPointer(this), from, r](const Confirmation& c)
    {
        if (self)
        {
            self->answered(from, r, c);
        }
    };

    m_askRun(question, std::move(onRunAnswered));
}

void ScriptDesk::answered(const From& from, const ScriptRunRequest& r, const Confirmation& c)
{
    if (c.answer == Answer::Stage)
    {
        return stage(from, r);
    }

    if (c.answer != Answer::Run || m_sending)
    {
        return;
    }

    if (!c.key.none())
    {
        m_console.rememberKey(c.key);
    }

    ScriptRunRequest confirmed = r;
    confirmed.schedule = c.schedule;

    send(from, confirmed, c.key, c.to);
}

void ScriptDesk::send(const From& from, const ScriptRunRequest& r, const keys::KeyRef& key,
                      const PrivateScripts::To& to)
{
    auto built =
        PushPlanner::buildScript(r.script, r.target, QDateTime::currentDateTimeUtc(), nextFloor(), r.validMinutes);

    if (r.schedule)
    {
        built = fleet::CommandBuilder::scheduled(std::move(built), *r.schedule);
    }

    if (!built.command)
    {
        m_console.notice(QString::fromStdString(built.error), Tone::Danger);
        return;
    }

    m_sending = true;
    m_serial = built.command->serial;

    const QString id = QString::fromStdString(built.command->id);

    auto done = [self = QPointer<ScriptDesk>(this), from, r, id, to](bool ok, const QString& message)
    {
        if (!self)
        {
            return;
        }

        self->m_sending = false;

        if (ok)
        {
            self->sent(from, r, id, to);
        }
        else
        {
            self->say(from, message, Tone::Danger);
        }
    };

    m_console.send(*built.command, key, to, std::move(done));
}

void ScriptDesk::sent(const From& from, const ScriptRunRequest& r, const QString& command, const PrivateScripts::To& to)
{
    m_command = command;

    if (m_console.named && r.named)
    {
        m_console.named(command, r.name);
    }

    const auto held = from.lock();

    if (!held)
    {
        return;
    }

    held->m_command = command;
    held->m_runs.sent(command, r);
    held->m_target = r.target;
    held->m_to = to;

    const ScriptReach reach =
        ScriptReach::of(m_client->machines(), r.target, QString::fromStdString(r.script.interpreter));
    const QString where = reach.machines() == 1 ? (reach.run + reach.offline + reach.cannot).first()
                                                : QStringLiteral("%1 machines").arg(reach.machines());

    held->sent(command, where);
}

void ScriptDesk::stageThis(Seat& seat)
{
    QString why;
    if (const auto answer = seat.request(&why))
    {
        stage(seat.m_self, *answer);
    }
    else
    {
        seat.say(why, Tone::Danger);
    }
}

void ScriptDesk::stage(const From& from, const ScriptRunRequest& r)
{
    if (!m_console.stage)
    {
        return;
    }

    rollout::Plan plan;
    plan.id = rollout::Plan::newId();
    plan.created = base::Time::now();
    plan.server = rollout::Plan::canonicalServer(m_client->server().toString().toStdString());

    for (const char* ring : { "5%", "25%", "everyone" })
    {
        plan.rings.push_back(*rollout::PlanCodec::ringFromText(ring));
    }

    rollout::CommandChange change;
    change.command.action = fleet::CommandAction::RunScript;
    change.command.script = r.script;
    change.validForMinutes = r.validMinutes;

    plan.command = std::move(change);
    plan.name = r.name.isEmpty() ? plan.change() : r.name.left(100).toStdString();

    auto arch = [this, self = QPointer(this), from]
    {
        if (self)
        {
            say(from, QStringLiteral("Saved as a staged rollout. Approve its first ring on the Rollouts page."),
                Tone::Success);
        }
    };

    m_console.stage(plan, std::move(arch));
}

void ScriptDesk::stop(const Seat& seat, bool everywhere, const QString& machine)
{
    if (seat.m_command.isEmpty())
    {
        return;
    }

    fleet::CommandTarget target;

    if (everywhere && seat.m_target)
    {
        target = *seat.m_target;
    }
    else if (!machine.isEmpty())
    {
        target.machines = { machine.toStdString() };
    }

    const auto built = fleet::CommandBuilder::buildJob({ fleet::JobControl::Op::Stop, seat.m_command.toStdString() },
                                                       target, base::Time::now(), nextFloor(), 60);

    if (built.command)
    {
        m_serial = built.command->serial;
    }

    const QJsonObject object = m_client->machine(machine);
    const QString name = object.isEmpty() ? machine.left(12) : MachinesModel::displayName(object);

    m_console.control(
        built, everywhere ? QStringLiteral("Stop the script (%1) on every machine it was sent to.").arg(seat.m_command)
                          : QStringLiteral("Stop the script (%1) on %2.").arg(seat.m_command, name));
}

} // namespace updraft::fleet_ui
