#include "updraft/fleet_ui/CommandOutput.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet_ui/ConsoleCore.h"
#include "updraft/fleet_ui/RemovedText.h"
#include "updraft/fleet_ui/ScriptOutputView.h"
#include "updraft/fleet_ui/WorkControls.h"

#include <QSet>

namespace updraft::fleet_ui {

using ui_style::Tone;

CommandOutput::CommandOutput(ConsoleCore *core, QObject *parent)
    : QObject(parent), m_core(core), m_timer(core->client()), m_feed(core->client()), m_machines({"text", "line", "tone"})
{
    m_timer.setInterval(kPollMs);
    connect(&m_timer, &LiveTimer::timeout, this, &CommandOutput::poll);
    connect(core->client(), &QtFleetClient::machinesChanged, this, [this] { if (!m_command.isEmpty()) rebuild(); });   // their names
}

bool CommandOutput::has(const QString &action)
{
    static const QSet<QString> actions{"run-script", "restart", "collect", "fetch", "netboot", "packages", "vm", "install", "rollback"};
    return actions.contains(action);
}

Tone CommandOutput::toneOf(const QJsonObject &r)
{
    const QString install = r.value(u"install").toString();
    if (!install.isEmpty()) return install == u"succeeded" ? Tone::Success : install == u"failed" || install == u"rolledback" ? Tone::Danger : Tone::Accent;
    if (!JobControls::ended(r)) return Tone::Accent;
    return r.value(u"outcome").toString() == u"applied" ? Tone::Success : Tone::Danger;
}

QString CommandOutput::aboutText(const QJsonObject &r, const fleet::CommandKeys &keys)
{
    QStringList out;
    const bool final = r.value(u"final").toBool();
    if (final && r.value(u"exit_code").isDouble()) out << tr("Exit code %1").arg(r.value(u"exit_code").toInt()) + (r.value(u"timed_out").toBool() ? tr(" (timed out)") : QString());
    if (!r.value(u"checks").toArray().isEmpty()) out << tr("Checks: %1").arg(ScriptOutputView::checksText(r));
    if (const QString who = SignerText::of(r, keys); !who.isEmpty())
        out << (r.value(u"outcome").toString() == u"refused" ? tr("Refused; the command names %1") : tr("Signed by %1, as the machine reported")).arg(who);
    return out.join(QStringLiteral(". "));
}

void CommandOutput::watch(const QString &command)
{
    if (command == m_command) return;
    ++m_generation;
    m_command = command;
    m_known = false;
    m_problem.clear();
    m_removed.clear();
    m_results = {};
    m_feed.show({}, {});
    rebuild();
    m_timer.setTopics(command.isEmpty() ? QStringList() : QStringList{QStringLiteral("command:") + command});
    if (command.isEmpty()) return m_timer.stop();
    m_timer.start();
    poll();
}

void CommandOutput::poll()
{
    if (m_command.isEmpty()) return;
    m_core->client()->poll(QStringLiteral("/admin/commands/%1/machines").arg(m_command), [this, self = QPointer(this), generation = m_generation](int status, const QJsonObject &body) {
        if (self && generation == m_generation) take(status, body);
    });
    m_feed.poll();
}

// What can't be asked for now is not shown as if it were how things are.
void CommandOutput::take(int status, const QJsonObject &body)
{
    const QString message = body.value(u"message").toString();
    m_problem = status == 200 ? QString() : status == 0 ? tr("The fleet server can't be reached.") : message.isEmpty() ? tr("The server answered %1.").arg(status) : message;
    m_known = true;
    m_results = status == 200 ? body.value(u"machines").toArray() : QJsonArray();
    m_removed = status == 200 ? RemovedText::note(body, tr("The command")) : QString();
    rebuild();
    if (m_machines.count() > 0 && m_machines.rowOf(chosen()) < 0) choose(m_machines.rows().first().value(QStringLiteral("key")).toString());   // so output shows at once
}

void CommandOutput::rebuild()
{
    QHash<QString, QString> names;
    for (const QJsonValue &m : m_core->client()->machines()) names.insert(m[u"id"].toString(), MachinesModel::displayName(m.toObject()));
    QList<QVariantMap> rows;
    for (const QJsonValue &v : m_results) {
        const QString id = v[u"machine"].toString();
        rows << QVariantMap{{"key", id}, {"text", names.value(id, id.left(12))}, {"line", ScriptOutputView::outcomeText(v.toObject())}, {"tone", int(toneOf(v.toObject()))}};
    }
    m_machines.put(rows);
    m_feed.setJob(result());
    emit changed();
}

QJsonObject CommandOutput::result() const
{
    for (const QJsonValue &v : m_results) if (v[u"machine"].toString() == chosen()) return v.toObject();
    return {};
}

void CommandOutput::choose(const QString &machine)
{
    m_feed.show(m_command, machine);
    m_feed.setJob(result());
    emit changed();
}

QString CommandOutput::about() const { return aboutText(result(), m_core->pending()->keys()); }

int CommandOutput::state() const
{
    if (m_machines.count() > 0) return Shown;
    if (!m_problem.isEmpty()) return Failed;
    return m_known ? Empty : Loading;
}

QString CommandOutput::title() const
{
    switch (state()) {
    case Loading: return tr("Loading");
    case Failed: return tr("The results can't be loaded");
    case Empty: return m_removed.isEmpty() ? tr("No answer yet") : tr("Removed");
    default: return {};
    }
}

QString CommandOutput::words() const { return state() == Failed ? m_problem : state() == Empty ? m_removed.isEmpty() ? tr("Machines answer with their next report.") : m_removed : QString(); }

} // namespace updraft::fleet_ui
