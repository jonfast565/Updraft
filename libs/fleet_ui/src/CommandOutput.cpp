#include "updraft/fleet_ui/CommandOutput.h"

#include "updraft/console_core/ConsoleCore.h"
#include "updraft/fleet_forms/ApproverText.h"
#include "updraft/fleet_forms/FleetTrust.h"
#include "updraft/fleet_forms/JobControls.h"
#include "updraft/fleet_forms/MachinesModel.h"
#include "updraft/fleet_forms/QtFleetClient.h"
#include "updraft/fleet_forms/RemovedText.h"
#include "updraft/fleet_forms/ResultText.h"

#include <QLocale>
#include <QSet>

namespace updraft::fleet_ui
{

using ui_style::Tone;

CommandOutput::CommandOutput(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_timer(core->client()),
      m_feed(core->client()),
      m_machines({ "text", "line", "tone", "when" })
{
    m_timer.setInterval(kPollMs);
    connect(&m_timer, &LiveTimer::timeout, this, &CommandOutput::poll);

    const auto onMachinesChanged = [this]
    {
        if (!m_command.isEmpty())
        {
            rebuild();
        }
    };

    connect(core->client(), &QtFleetClient::machinesChanged, this,
            onMachinesChanged); // their names
}

bool CommandOutput::has(const QString& action)
{
    static const QSet<QString> actions
    {
        "run-script", "restart", "collect", "fetch", "netboot", "packages", "vm", "install", "rollback"
    };

    return actions.contains(action);
}

QString CommandOutput::startOf(const QJsonValue& run)
{
    const QString began = run[u"started"].toString();

    return QLocale().toString(
        QDateTime::fromString(began.isEmpty() ? run[u"received"].toString() : began, Qt::ISODate).toLocalTime(),
        tr("MMM d, HH:mm"));
}

Tone CommandOutput::toneOf(const QJsonObject& r)
{
    const QString install = r.value(u"install").toString();
    if (!install.isEmpty())
    {
        return install == u"succeeded"                            ? Tone::Success
               : install == u"failed" || install == u"rolledback" ? Tone::Danger
                                                                  : Tone::Accent;
    }

    if (!JobControls::ended(r))
    {
        return Tone::Accent;
    }

    return r.value(u"outcome").toString() == u"applied" ? Tone::Success : Tone::Danger;
}

QString CommandOutput::aboutText(const QJsonObject& r, const Trust& trust)
{
    QStringList out;

    const bool final = r.value(u"final").toBool();
    if (final && r.value(u"exit_code").isDouble())
    {
        out << tr("Exit code %1").arg(r.value(u"exit_code").toInt()) +
                   (r.value(u"timed_out").toBool() ? tr(" (timed out)") : QString());
    }

    if (!r.value(u"checks").toArray().isEmpty())
    {
        out << tr("Checks: %1").arg(ResultText::checks(r));
    }

    if (const QString who = ApproverText::of(r, trust); !who.isEmpty())
    {
        out << (r.value(u"outcome").toString() == u"refused" ? tr("Refused; the command names %1")
                                                             : tr("Approved by %1, as the machine reported"))
                   .arg(who);
    }

    return out.join(QStringLiteral(". "));
}

void CommandOutput::watch(const QString& command, bool scheduled)
{
    if (command == m_command && scheduled == m_scheduled)
    {
        return;
    }

    ++m_generation;
    m_command = command;
    m_scheduled = scheduled;
    m_known = m_runsKnown = false;
    m_chosen.clear();
    m_runs = {};
    m_problem.clear();
    m_runsProblem.clear();
    m_removed.clear();
    m_results = {};
    m_feed.show({}, {});
    rebuild();
    m_timer.setTopics(command.isEmpty() ? QStringList() : QStringList{ QStringLiteral("command:") + command });

    if (command.isEmpty())
    {
        return m_timer.stop();
    }

    m_timer.start();
    poll();
}

void CommandOutput::poll()
{
    if (m_command.isEmpty())
    {
        return;
    }

    auto done = [this, self = QPointer(this), generation = m_generation](int status, const QJsonObject& body)
    {
        if (self && generation == m_generation)
        {
            take(status, body);
        }
    };

    m_core->client()->poll(QStringLiteral("/admin/commands/%1/machines").arg(m_command), std::move(done));

    if (m_scheduled)
    {
        auto onRuns = [this, self = QPointer(this), generation = m_generation](int status, const QJsonObject& body)
        {
            if (self && generation == m_generation)
            {
                takeRuns(status, body);
            }
        };

        m_core->client()->poll(QStringLiteral("/admin/commands/%1/runs").arg(m_command), std::move(onRuns));
    }

    m_feed.poll();
}

// What can't be asked for now is not shown as if it were how things are.
void CommandOutput::take(int status, const QJsonObject& body)
{
    m_problem = problemOf(status, body);
    m_known = true;
    m_results = status == 200 ? body.value(u"machines").toArray() : QJsonArray();
    m_removed = status == 200 ? RemovedText::note(body, tr("The command")) : QString();
    rebuild();
}

QString CommandOutput::problemOf(int status, const QJsonObject& body)
{
    const QString message = body.value(u"message").toString();

    return status == 200       ? QString()
           : status == 0       ? tr("The fleet server can't be reached.")
           : message.isEmpty() ? tr("The server answered %1.").arg(status)
                               : message;
}

// The newest come first. Machines in other time zones run at other moments, so a run is one start, on however many
// machines.
void CommandOutput::takeRuns(int status, const QJsonObject& body)
{
    m_runsProblem = problemOf(status, body);
    m_runsKnown = status == 200;
    m_runs = {};

    const QJsonArray all = m_runsKnown ? body.value(u"runs").toArray() : QJsonArray();

    QSet<QString> starts;
    for (const QJsonValue& r : all)
    {
        const QString id = r[u"command"].toString();

        if (!starts.contains(id) && starts.size() == kRuns)
        {
            continue;
        }

        starts.insert(id);
        m_runs.append(r);
    }

    m_cut = all.size() >= kMostResults && m_runs.size() == all.size();
    rebuild();
}

QString CommandOutput::keyOf(const QJsonValue& r)
{
    const QString run = r[u"command"].toString();
    const QString machine = r[u"machine"].toString();

    return run.isEmpty() ? machine : run + u'@' + machine;
}

void CommandOutput::rebuild()
{
    QHash<QString, QString> names;

    for (const QJsonValue& m : m_core->client()->machines())
    {
        names.insert(m[u"id"].toString(), MachinesModel::displayName(m.toObject()));
    }

    QList<QVariantMap> rows;

    const bool waits = m_scheduled && !m_runsKnown; // for the runs, rather than show the machines for a moment
    for (const QJsonValue& v : waits ? QJsonArray() : shown())
    {
        const QString id = v[u"machine"].toString();
        rows << QVariantMap
        {
            {
                "key",
                keyOf(v)
            },
            {
                "text",
                names.value(id, id.left(12))
            },
            {
                "line",
                ResultText::outcome(v.toObject())
            },
            {
                "tone",
                int(toneOf(v.toObject()))
            },
            {
                "when",
                m_runs.isEmpty() ? QString() : startOf(v)
            }
        };
    }

    m_machines.put(rows);

    if (!rows.isEmpty() && m_machines.rowOf(m_chosen) < 0)
    {
        return choose(rows.first().value(QStringLiteral("key")).toString()); // so output shows at once
    }

    m_feed.setJob(result());
    emit changed();
}

QJsonObject CommandOutput::result() const
{
    for (const QJsonValue& v : shown())
    {
        if (keyOf(v) == m_chosen)
        {
            return v.toObject();
        }
    }

    return {};
}

void CommandOutput::choose(const QString& key)
{
    m_chosen = key;

    const QJsonObject object = result();

    m_feed.show(object.value(u"command").toString(m_command), object.value(u"machine").toString(key));
    m_feed.setJob(object);
    emit changed();
}

QString CommandOutput::heading() const
{
    return m_runs.isEmpty() ? QString() : m_cut ? tr("Latest %1 results").arg(m_runs.size()) : tr("Latest runs");
}

QString CommandOutput::about() const
{
    return aboutText(result(), m_core->fleetTrust()->trust());
}

int CommandOutput::state() const
{
    if (m_machines.count() > 0)
    {
        return Shown;
    }

    if (!m_problem.isEmpty() || !m_runsProblem.isEmpty())
    {
        return Failed;
    }

    return m_known && (!m_scheduled || m_runsKnown) ? Empty : Loading;
}

QString CommandOutput::title() const
{
    switch (state())
    {
    case Loading:
        return tr("Loading");
    case Failed:
        return tr("The results can't be loaded");
    case Empty:
        return m_removed.isEmpty() ? tr("No answer yet") : tr("Removed");
    default:
        return {};
    }
}

QString CommandOutput::words() const
{
    return state() == Failed  ? m_problem.isEmpty() ? m_runsProblem : m_problem
           : state() == Empty ? m_removed.isEmpty() ? tr("Machines answer with their next report.") : m_removed
                              : QString();
}

} // namespace updraft::fleet_ui
