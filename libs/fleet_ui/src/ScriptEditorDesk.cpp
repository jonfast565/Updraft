#include "updraft/fleet_ui/ScriptEditorDesk.h"

#include "updraft/base/Process.h"
#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet_forms/JobControls.h"
#include "updraft/fleet_forms/PrivateScripts.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/SessionController.h"
#include "updraft/fleet_ui/LimitsText.h"
#include "updraft/keys/State.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/script_text/ScriptLanguages.h"

#include <cmath>
#include <iterator>

namespace updraft::fleet_ui
{

using fleet::Script;
using ui_style::Tone;

namespace
{

constexpr int kPeriods[] = { 15, 60, 24 * 60, 7 * 24 * 60 }; // minutes, as periods() lists them

}

QString ScriptEditorDesk::q(const std::string& s)
{
    return QString::fromStdString(s);
}

ScriptEditorDesk::ScriptEditorDesk(ConsoleCore* core, const QString& draftsDir, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_source(draftsDir),
      m_live(core),
      m_results(core->client(), &m_board),
      m_warnings({ "text", "line", "end" }),
      m_limit(QString::number(Script::kDefaultTimeoutSec / 60))
{
    m_soon.setSingleShot(true);
    m_soon.setInterval(200);
    connect(&m_soon, &QTimer::timeout, this, &ScriptEditorDesk::work);

    const auto onEdited = [this]
    {
        m_soon.start();
        emit changed();
    };

    connect(&m_source, &ScriptSource::edited, this, onEdited);
    connect(&m_source, &ScriptSource::replaced, this, &ScriptEditorDesk::work);
    connect(&m_source, &ScriptSource::said, this, &ScriptEditorDesk::say);
    connect(&m_target, &TargetModel::changed, this, &ScriptEditorDesk::work);
    connect(&m_checks, &ChecksModel::changed, this, &ScriptEditorDesk::work);

    const auto onChanged = [this]
    {
        ScriptDesk::ranOn(*this, m_live.results());
        emit changed();
    };

    connect(&m_live, &CommandOutput::changed, this, onChanged);
    connect(&m_board, &ResultsBoard::keyWanted, core->client(), &QtFleetClient::keyWanted);

    const auto onKeysChanged = [this](bool given)
    {
        if (given)
        {
            m_board.keysCame();
        }
    };

    connect(core->client(), &QtFleetClient::keysChanged, &m_board, onKeysChanged);
    connect(core->client(), &QtFleetClient::machinesChanged, this, &ScriptEditorDesk::look);
    connect(core->session(), &SessionController::changed, this, &ScriptEditorDesk::changed);
    connect(core->privateScripts(), &PrivateScripts::changed, this, &ScriptEditorDesk::changed);
    look();
}

ScriptDesk* ScriptEditorDesk::desk() const
{
    return m_core->scriptDesk();
}

void ScriptEditorDesk::look()
{
    m_target.setMachines(m_core->client()->machines());
    m_selection = desk() ? desk()->selectedMachines() : QStringList();
    emit changed();
}

void ScriptEditorDesk::choose(const QStringList& machines)
{
    look();
    m_core->privateScripts()->refresh(); // somebody may have vouched for a machine since

    if (!machines.isEmpty())
    {
        m_target.choose({ false, {}, QtText::toStd(machines) });
    }
}

std::optional<ScriptRunRequest> ScriptEditorDesk::request(QString* why) const
{
    ScriptRunRequest request;
    request.script.interpreter = m_source.interpreter().toStdString();
    request.script.body = m_source.body().toStdString();
    request.target = m_target.target();
    request.validMinutes = kPeriods[m_period];
    request.name = m_source.name();

    if (request.script.body.empty())
    {
        *why = tr("The script is empty.");

        return std::nullopt;
    }

    if (!limitsInto(&request.script, why))
    {
        return std::nullopt;
    }

    return request;
}

void ScriptEditorDesk::say(const QString& text, Tone tone)
{
    m_said = text;
    m_saidTone = tone;
    emit saidChanged();
}

void ScriptEditorDesk::sent(const QString& command, const QString& where)
{
    m_again = where;
    m_live.watch(command);
    m_results.watch({ command });
    say(tr("Sent to %1. Machines pick it up at their next report.").arg(where), Tone::Success);
    setTab(Live);
    emit changed();
}

void ScriptEditorDesk::forget()
{
    m_again.clear();
    m_live.watch({});
    m_results.watch({});
    m_board.clear({}, ResultsSink::Blank::Nothing);
    dismiss();
    emit changed();
}

QString ScriptEditorDesk::reach() const
{
    const PushTarget target = m_target.target();

    if (target.isEmpty())
    {
        return {};
    }

    return ScriptReach::of(m_target.known(), target, m_source.interpreter())
        .text(q(fleet::ScriptLanguages::displayName(m_source.interpreter().toStdString())));
}

void ScriptEditorDesk::useSelection()
{
    look();

    if (!m_selection.isEmpty())
    {
        m_target.choose({ false, {}, QtText::toStd(m_selection) });
    }
}

QString ScriptEditorDesk::missed() const
{
    const PushTarget target = m_target.target();

    return target.isEmpty() ? QString() : m_core->privateScripts()->offer(target, false).problem;
}

void ScriptEditorDesk::setArguments(const QString& text)
{
    m_arguments = text;
    work();
}

void ScriptEditorDesk::setLimit(const QString& minutes)
{
    m_limit = minutes;
    emit changed();
}

void ScriptEditorDesk::setPeriod(int i)
{
    if (i < 0 || i >= int(std::size(kPeriods)))
    {
        return;
    }

    m_period = i;
    emit changed();
}

QString ScriptEditorDesk::argumentsProblem() const
{
    if (m_arguments.count(u'"') % 2)
    {
        return tr("A quotation mark is not closed.");
    }

    return base::Process::splitCommand(m_arguments.toStdString()).size() > Script::kMaxArgs
               ? tr("At most %1 arguments.").arg(Script::kMaxArgs)
               : QString();
}

QString ScriptEditorDesk::limitProblem() const
{
    bool ok = false;
    const int minutes = m_limit.trimmed().toInt(&ok);

    return ok && minutes >= 1 && minutes <= Script::kMaxTimeoutSec / 60
               ? QString()
               : tr("1 to %1 minutes.").arg(Script::kMaxTimeoutSec / 60);
}

bool ScriptEditorDesk::limitsInto(Script* s, QString* why) const
{
    for (const QString& problem : { argumentsProblem(), m_checks.problem(), limitProblem() })
    {
        if (!problem.isEmpty())
        {
            *why = problem;

            return false;
        }
    }

    const auto checks = PushPlanner::parseChecks(m_checks.text(), why);

    if (!checks)
    {
        return false;
    }

    s->checks = *checks;
    s->args = base::Process::splitCommand(m_arguments.toStdString());
    s->timeoutSec = m_limit.trimmed().toInt() * 60;
    return true;
}

void ScriptEditorDesk::setLimits(const Script& s)
{
    m_arguments = LimitsText::arguments(s);
    m_limit = QString::number(qMax(1, s.timeoutSec / 60));
    m_checks.setText(LimitsText::checks(s)); // its change measures all of it
}

void ScriptEditorDesk::work()
{
    m_soon.stop();
    measure();
    fillWarnings();
    emit changed();
}

void ScriptEditorDesk::measure()
{
    fleet::Command command;
    QString why;
    command.action = fleet::CommandAction::RunScript;
    command.id = std::string(20, 'x');
    command.serial = 1'000'000'000;
    command.script.interpreter = m_source.interpreter().toStdString();
    command.script.body = m_source.body().toStdString();

    limitsInto(&command.script, &why);

    const PushTarget target = m_target.target();

    command.allMachines = target.all;
    command.machines = target.machines;
    command.hostGroups = target.groups;
    m_bytes = qsizetype(command.script.body.size());

    const double text = double(m_bytes) / Script::kMaxBody;
    const double whole = double(fleet::CommandCodec::encode(command).size()) / fleet::CommandCodec::kMaxPayloadBytes;

    m_full = int(std::ceil(qMax(text, whole) * 100));
}

QString ScriptEditorDesk::size() const
{
    return tr("%1 of %2 KiB (%3%)").arg(double(m_bytes) / 1024, 0, 'f', 1).arg(Script::kMaxBody / 1024).arg(m_full);
}

void ScriptEditorDesk::fillWarnings()
{
    std::vector<std::string> platforms;

    for (const QString& p : ScriptReach::platforms(m_target.known(), m_target.target()))
    {
        platforms.push_back(p.toStdString());
    }

    QList<QVariantMap> rows;

    for (const fleet::ScriptWarning& w :
         fleet::ScriptLint::check(m_source.interpreter().toStdString(), m_source.body().toStdString(), platforms))
    {
        rows << QVariantMap
        {
            {
                "key",
                QString::number(rows.size())
            },
            {
                "text",
                q(w.text)
            },
            {
                "line",
                w.line
            },
            {
                "end",
                w.line > 0 ? tr("Line %1").arg(w.line) : QString()
            }
        };
    }

    m_warnings.put(rows);
}

void ScriptEditorDesk::goToWarning(const QString& key)
{
    const int row = m_warnings.rowOf(key),
              line = row < 0 ? 0 : m_warnings.rows()[row].value(QStringLiteral("line")).toInt();
    if (line > 0 && m_source.document())
    {
        m_source.document()->goToLine(line);
    }
}

void ScriptEditorDesk::checkSyntax()
{
    say(tr("Checking…"), Tone::Neutral);

    auto err = [this, id = m_source.interpreter().toStdString(),
                text = m_source.body().toStdString()](const std::atomic<bool>& cancelled)
    {
        const auto isCancelled = [&cancelled]
        {
            return cancelled.load();
        };

        const auto checked = fleet::ScriptSyntax::check(id, text, isCancelled);

        auto showResult = [this, checked]
        {
            using S = fleet::ScriptSyntax::State;

            const QString first = q(checked.text).section(u'\n', 0, 1);
            if (checked.state == S::Ok)
            {
                say(tr("Syntax OK, says %1 on this computer.").arg(q(checked.checker)), Tone::Success);
            }
            else if (checked.state == S::Problems)
            {
                say(QStringLiteral("%1: %2").arg(q(checked.checker), first), Tone::Danger);
            }
            else
            {
                say(tr("Not checked. %1").arg(first), Tone::Neutral);
            }
        };

        return BackgroundJob::Finish(std::move(showResult));
    };

    m_checking.start(std::move(err));
}

QStringList ScriptEditorDesk::tabs() const
{
    return
    {
        m_warnings.count() == 0 ? tr("Warnings") : tr("Warnings (%1)").arg(m_warnings.count()), tr("Live output"),
        tr("Results")
    };
}

void ScriptEditorDesk::setTab(int tab)
{
    if (tab < Warnings || tab > Results || tab == m_tab)
    {
        return;
    }

    m_tab = tab;
    emit changed();
}

QString ScriptEditorDesk::role() const
{
    if (!m_core->client()->configured() || m_core->session()->ended())
    {
        return tr("Sign in first.");
    }

    return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator");
}

QString ScriptEditorDesk::whyNotSend() const
{
    if (const QString why = role(); !why.isEmpty())
    {
        return why;
    }

    QString why;

    if (m_bytes == 0)
    {
        return tr("The script is empty.");
    }

    if (m_full > 100)
    {
        return tr("Too large to send.");
    }

    Script script;

    return limitsInto(&script, &why) ? QString() : why;
}

QString ScriptEditorDesk::whyNotRun() const
{
    if (const QString why = whyNotSend(); !why.isEmpty())
    {
        return why;
    }

    return m_target.target().isEmpty() ? tr("Choose who it is for.") : QString();
}

QString ScriptEditorDesk::whyNotAgain() const
{
    return m_again.isEmpty() ? tr("It has not run from here yet.") : whyNotSend();
}

QString ScriptEditorDesk::whyNotStage() const
{
    return whyNotSend();
}

bool ScriptEditorDesk::running(const QJsonObject& result)
{
    QJsonObject job = result;

    job.insert(QStringLiteral("action"), QStringLiteral("run-script"));
    return !result.isEmpty() && JobControls::of(job).stop;
}

QString ScriptEditorDesk::whyNotStop() const
{
    if (const QString why = role(); !why.isEmpty())
    {
        return why;
    }

    for (const QJsonValue& v : m_live.results())
    {
        if (v[u"machine"].toString() == m_live.chosen() && running(v.toObject()))
        {
            return {};
        }
    }

    return tr("It is not running there.");
}

QString ScriptEditorDesk::whyNotStopAll() const
{
    if (const QString why = role(); !why.isEmpty())
    {
        return why;
    }

    for (const QJsonValue& v : m_live.results())
    {
        if (running(v.toObject()))
        {
            return {};
        }
    }

    return tr("It is not running anywhere.");
}

void ScriptEditorDesk::run()
{
    if (work(); whyNotRun().isEmpty())
    {
        desk()->run(*this, false);
    }
}

void ScriptEditorDesk::runAgain()
{
    if (work(); whyNotAgain().isEmpty())
    {
        desk()->run(*this, true);
    }
}

void ScriptEditorDesk::stage()
{
    if (work(); whyNotStage().isEmpty())
    {
        desk()->stageThis(*this);
    }
}

void ScriptEditorDesk::stop()
{
    if (whyNotStop().isEmpty())
    {
        desk()->stop(*this, false, m_live.chosen());
    }
}

void ScriptEditorDesk::stopAll()
{
    if (whyNotStopAll().isEmpty())
    {
        desk()->stop(*this, true, {});
    }
}

} // namespace updraft::fleet_ui
