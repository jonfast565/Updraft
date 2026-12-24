#include "updraft/fleet_ui/ScriptDesk.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/fleet_ui/MachinesModel.h"

namespace updraft::fleet_ui {

using Answer = ScriptDesk::Confirmation::Answer;
using ui_style::Tone;

ScriptDesk::ScriptDesk(QtFleetClient *client, Console console, const QString &draftsDir, QObject *parent)
    : QObject(parent), m_client(client), m_console(std::move(console)), m_draftsDir(draftsDir)
{
    m_confirm = [this](const ScriptRunRequest &r, const ScriptReach &reach, const std::vector<fleet::ScriptWarning> &warnings) {
        ScriptRunDialog dlg(r, reach, warnings, QString::fromStdString(m_console.lastKey().path()), bool(m_console.stage), m_window);
        dlg.setPrivate(m_console.privately);
        const int code = dlg.exec();
        return Confirmation{code == QDialog::Accepted ? Answer::Run : code == ScriptRunDialog::kStage ? Answer::Stage : Answer::Cancel, dlg.key(), dlg.encrypt()->on()};
    };
    connect(m_client, &QtFleetClient::machinesChanged, this, &ScriptDesk::refreshMachines);
}

ScriptDesk::~ScriptDesk() { delete m_window; }

ScriptEditorWindow *ScriptDesk::window()
{
    if (m_window) return m_window;
    m_window = new ScriptEditorWindow(m_draftsDir);
    m_window->setCanStage(bool(m_console.stage));
    m_live = new ScriptOutputWatcher(m_client, m_window->live(), this);
    m_results = new ResultsWatcher(m_client, m_window->results(), this);
    connect(m_window->results(), &ResultsView::keyRequested, m_client, &QtFleetClient::keyWanted);
    using W = ScriptEditorWindow;
    connect(m_window, &W::runRequested, this, [this] { run(false); });
    connect(m_window, &W::runAgainRequested, this, [this] { run(true); });
    connect(m_window, &W::stageRequested, this, &ScriptDesk::stageThis);
    connect(m_window, &W::stopRequested, this, [this](bool everywhere) { stop(everywhere, m_window->live()->selectedMachine()); });
    connect(m_window->live(), &ScriptOutputView::resultsChanged, this, [this] { ranOn(m_window->live()->machines()); });
    connect(m_window->results(), &ResultsView::saved, this, [this](bool ok, const QString &text) { m_console.notice(text, ok ? Tone::Success : Tone::Danger); });
    refreshMachines();
    return m_window;
}

void ScriptDesk::refreshMachines()
{
    if (!m_window) return;
    const QJsonArray machines = m_client->machines();
    QHash<QString, QString> names;
    for (const QJsonValue &v : machines) names.insert(v.toObject().value(u"id").toString(), MachinesModel::displayName(v.toObject()));
    m_window->live()->setMachineNames(names);
    m_window->targets()->setMachines(machines);
    m_window->targets()->setConsoleSelection(m_console.selectedMachines());
}

void ScriptDesk::open(const QStringList &machines)
{
    if (Seat *s = seat()) return s->show(machines);
    ScriptEditorWindow *w = window();
    refreshMachines();
    if (!machines.isEmpty()) w->targets()->choose(machines);
    w->show();
    w->raise();
    w->activateWindow();
    w->edit()->setFocus();
}

void ScriptDesk::openText(const Text &text, const QStringList &machines)
{
    if (text.body.isEmpty()) return;
    if (Seat *s = seat()) return s->openText(text, machines);
    if (!window()->mayReplace()) return;
    if (const QString why = m_window->openText(text.interpreter, text.body, text.origin); !why.isEmpty()) return m_console.notice(why, Tone::Danger);
    m_window->targets()->setLimits(text.limits);   // not the arguments and checks of the script before
    open(machines);
}

QString ScriptDesk::originOf(const QString &command, JobsView::Source source)
{
    const QString origin = QStringLiteral("From Script history (%1). %2").arg(command, JobsView::sourceText(source));
    return source == JobsView::Source::Server ? origin + QStringLiteral(" Its arguments and checks are the server's copy too: read them before you run it.") : origin;
}

void ScriptDesk::openFromHistory(const JobsView *view)
{
    openText({view->shownInterpreter(), view->shownBody(), originOf(view->selectedCommand(), view->source()), view->shownScript()});
}

void ScriptDesk::openFix(const QString &rule, const fleet::RuleFix &fix, const QStringList &machines)
{
    openText({QString::fromStdString(fix.interpreter), QByteArray::fromStdString(fix.script), QStringLiteral("Fix for “%1”, the server's copy. Read it before you run it.").arg(rule), {}}, machines);
}

qint64 ScriptDesk::nextFloor() const { return qMax(m_serial, m_console.lastSerial ? m_console.lastSerial() : PushPlanner::highestSerial(m_client->commands())); }

std::optional<ScriptRunRequest> ScriptDesk::request(QString *why)
{
    if (const Seat *s = seat()) return s->request(why);
    return window()->request(why);
}

void ScriptDesk::say(const QString &text, Tone tone)
{
    if (Seat *s = seat(false)) s->say(text, tone);
    else if (m_window) m_window->say(text);
}

// The request is a copy taken now: what is confirmed is what is signed, whatever is typed meanwhile.
void ScriptDesk::run(bool again)
{
    if (m_sending || (again && !m_lastTarget)) return;
    QString why;
    auto r = request(&why);
    if (!r) { m_console.notice(why, Tone::Danger); say(why, Tone::Danger); return; }
    if (again) r->target = *m_lastTarget;
    const auto trial = PushPlanner::buildScript(r->script, r->target, QDateTime::currentDateTimeUtc(), nextFloor(), r->validMinutes);
    if (!trial.command) { why = QString::fromStdString(trial.error); m_console.notice(why, Tone::Danger); say(why, Tone::Danger); return; }
    if (again && atOnce(*r)) { send(*r, m_console.lastKey(), m_encrypt); return; }
    ask(*r);
}

void ScriptDesk::offer(const ScriptRunRequest &r)
{
    if (!m_sending) ask(r);
}

bool ScriptDesk::againAsks() const
{
    const Seat *s = seat(false);
    QString why;
    auto r = s && m_lastTarget ? s->request(&why) : std::nullopt;
    if (!r) return true;
    r->target = *m_lastTarget;
    return !atOnce(*r);
}

void ScriptDesk::ask(const ScriptRunRequest &r)
{
    std::vector<std::string> platforms;
    for (const QString &p : ScriptReach::platforms(m_client->machines(), r.target)) platforms.push_back(p.toStdString());
    const Question q{r, ScriptReach::of(m_client->machines(), r.target, QString::fromStdString(r.script.interpreter)),
                     fleet::ScriptLint::check(r.script.interpreter, r.script.body, platforms), canStage()};
    if (m_askRun) return m_askRun(q, [self = QPointer(this), r](const Confirmation &c) { if (self) self->answered(r, c); });
    const Confirmation c = m_confirm(r, q.reach, q.warnings);
    if (c.answer != Answer::Run || !c.key.none()) answered(r, c);
}

void ScriptDesk::answered(const ScriptRunRequest &r, const Confirmation &c)
{
    if (c.answer == Answer::Stage) return stage(r);
    if (c.answer != Answer::Run || m_sending) return;
    if (!c.key.none()) m_console.rememberKey(c.key);
    send(r, c.key, c.encrypt);
}

void ScriptDesk::send(const ScriptRunRequest &r, const keys::KeyRef &key, bool encrypt)
{
    m_encrypt = encrypt;
    const auto built = PushPlanner::buildScript(r.script, r.target, QDateTime::currentDateTimeUtc(), nextFloor(), r.validMinutes);
    if (!built.command) { m_console.notice(QString::fromStdString(built.error), Tone::Danger); return; }
    m_sending = true;
    m_serial = built.command->serial;
    const QString id = QString::fromStdString(built.command->id);
    m_console.send(*built.command, key, encrypt, [self = QPointer<ScriptDesk>(this), r, id](bool ok, const QString &message) {
        if (!self) return;
        self->m_sending = false;
        if (ok) self->sent(r, id);
        else self->say(message, Tone::Danger);
    });
}

void ScriptDesk::sent(const ScriptRunRequest &r, const QString &command)
{
    m_command = command;
    m_runs.sent(command, r);
    m_lastTarget = r.target;
    const ScriptReach reach = ScriptReach::of(m_client->machines(), r.target, QString::fromStdString(r.script.interpreter));
    const QString where = reach.machines() == 1 ? (reach.run + reach.offline + reach.cannot).first() : QStringLiteral("%1 machines").arg(reach.machines());
    if (Seat *s = seat(false)) return s->sent(command, where);
    if (!m_window) return;
    m_window->setRunAgain(where);
    m_window->showSent(QStringLiteral("Sent to %1. Machines pick it up at their next report.").arg(where));
    m_live->watch(command);
    m_results->watch({command});
}

void ScriptDesk::stageThis()
{
    QString why;
    if (const auto r = request(&why)) stage(*r);
    else say(why, Tone::Danger);
}

void ScriptDesk::stage(const ScriptRunRequest &r)
{
    if (!m_console.stage) return;
    rollout::Plan p;
    p.id = rollout::Plan::newId();
    p.created = base::Time::now();
    p.server = rollout::Plan::canonicalServer(m_client->server().toString().toStdString());
    for (const char *ring : {"5%", "25%", "everyone"}) p.rings.push_back(*rollout::PlanCodec::ringFromText(ring));
    rollout::CommandChange c;
    c.command.action = fleet::CommandAction::RunScript;
    c.command.script = r.script;
    c.validForMinutes = r.validMinutes;
    p.command = std::move(c);
    p.name = r.name.isEmpty() ? p.change() : r.name.left(100).toStdString();
    m_console.stage(p, [this, self = QPointer(this)] {
        if (self) say(QStringLiteral("Saved as a staged rollout, not encrypted. Sign its first ring on the Rollouts page."), Tone::Success);
    });
}

void ScriptDesk::stop(bool everywhere, const QString &machine)
{
    if (m_command.isEmpty()) return;
    fleet::CommandTarget t;
    if (everywhere && m_lastTarget) t = *m_lastTarget;
    else if (!machine.isEmpty()) t.machines = {machine.toStdString()};
    const auto built = fleet::CommandBuilder::buildJob({fleet::JobControl::Op::Stop, m_command.toStdString()}, t, base::Time::now(), nextFloor(), 60);
    if (built.command) m_serial = built.command->serial;
    QString name = machine.left(12);
    for (const QJsonValue &v : m_client->machines()) if (v.toObject().value(u"id").toString() == machine) name = MachinesModel::displayName(v.toObject());
    m_console.control(built, everywhere ? QStringLiteral("Stop the script (%1) on every machine it was sent to.").arg(m_command) : QStringLiteral("Stop the script (%1) on %2.").arg(m_command, name));
}

} // namespace updraft::fleet_ui
