#include "updraft/fleet_ui/ScriptsDesk.h"
#include "updraft/fleet_ui/AsOf.h"
#include "updraft/fleet_ui/CheckKinds.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/code_edit/ScriptText.h"
#include "updraft/fleet/ScriptLanguages.h"
#include "updraft/fleet_ui/JobControls.h"
#include "updraft/fleet_ui/RemovedText.h"
#include "updraft/fleet_ui/ResultText.h"
#include "updraft/fleet_ui/SearchWords.h"

#include <QGuiApplication>

#include <algorithm>

namespace updraft::fleet_ui
{

using ui_style::Tone;
using Op = fleet::JobControl::Op;
using Source = ScriptOrigin::Source;

namespace
{

constexpr Op kOps[] = { Op::Stop, Op::Pause, Op::Resume };

}

ScriptsDesk::ScriptsDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_timer(core->client()),
      m_feed(core->client()),
      m_list({ "text", "line", "tone", "when", "chosen" }),
      m_checks({ "name", "what", "result", "tone" })
{
    m_timer.setInterval(kPollMs);
    connect(&m_timer, &LiveTimer::timeout, this, &ScriptsDesk::poll);
    connect(core->client(), &QtFleetClient::machinesChanged, this, &ScriptsDesk::rebuild); // their names
    connect(core->client(), &QtFleetClient::keysChanged, this,
            [this](bool given)
            {
                m_tried = m_tried || given;
                forgetScript();
                fetchScript();
            });
    connect(core->session(), &SessionController::changed, this, &ScriptsDesk::changed);
    connect(core->pending(), &PendingWatcher::changed, this, &ScriptsDesk::changed); // who approved
}

// ---- the list -----------------------------------------------------------------------------------------------------

void ScriptsDesk::setShown(bool on)
{
    if (on == m_onScreen)
    {
        return;
    }

    m_onScreen = on;
    watch();
}

void ScriptsDesk::watch()
{
    if (!m_onScreen)
    {
        return m_timer.stop();
    }

    m_timer.start();
    poll();
}

void ScriptsDesk::poll()
{
    fetch();

    if (!m_gotScript)
    {
        fetchScript();
    }

    m_feed.poll();
}

void ScriptsDesk::empty()
{
    ++m_round;
    m_known = false;
    m_jobs = {};
    m_machine.clear();
    m_problem.clear();
    m_kept.clear();
    rebuild();
}

void ScriptsDesk::fetch()
{
    if (!m_core->client()->configured())
    {
        return;
    }

    const QString path =
        m_machine.isEmpty() ? QStringLiteral("/admin/jobs") : QStringLiteral("/admin/jobs?machine=%1").arg(m_machine);
    m_core->client()->poll(path,
                           [this, self = QPointer(this), round = m_round](int status, const QJsonObject& body)
                           {
                               if (self && round == m_round)
                               {
                                   take(status, body);
                               }
                           });
}

// What was there stays while the server can't answer, and says from when it is. Refused, nothing stays.
void ScriptsDesk::take(int status, const QJsonObject& body)
{
    const QString message = body.value(u"message").toString();
    m_problem = status == 200       ? QString()
                : status == 0       ? tr("The fleet server can't be reached.")
                : message.isEmpty() ? tr("The server answered %1.").arg(status)
                                    : message;
    m_known = true;

    if (status == 0 || status >= 500)
    {
        return rebuild();
    }

    m_jobs = status == 200 ? body.value(u"jobs").toArray() : QJsonArray();
    m_kept = status == 200 ? RemovedText::kept(body, tr("Finished jobs")) : QString();
    m_asOf = QDateTime::currentDateTimeUtc();
    rebuild();
}

void ScriptsDesk::rebuild()
{
    const SearchWords words(m_search);
    QList<QVariantMap> rows;
    QSet<QString> there;

    for (const QJsonValue& v : m_jobs)
    {
        const QJsonObject j = v.toObject();

        if (m_kind == Scripts && j.value(u"action").toString() != u"run-script")
        {
            continue;
        }

        const QString key = keyOf(j), name = nameOf(j.value(u"machine").toString()),
                      line = tr("%1 · %2").arg(ResultText::outcome(j), m_core->scriptNames().describeJob(j));

        if (!words.in(name + u' ' + line))
        {
            continue;
        }

        there.insert(key);

        const QDateTime when = QDateTime::fromString(j.value(u"updated").toString(), Qt::ISODate).toLocalTime();
        rows << QVariantMap
        {
            {
                "key",
                key
            },
            {
                "text",
                name
            },
            {
                "line",
                line
            },
            {
                "tone",
                int(CommandOutput::toneOf(j))
            },
            {
                "when",
                QLocale().toString(when, tr("MMM d, HH:mm"))
            },
            {
                "chosen",
                m_chosen.contains(key)
            }
        };
    }

    m_list.put(rows);

    if (m_problem.isEmpty() || !m_jobs.isEmpty())
    {
        m_chosen.intersect(
            there); // what is not seen is not chosen; back from a failure with nothing to see, the same ones are
    }

    if (!m_chosen.isEmpty() && !m_chosen.contains(m_cursor))
    {
        for (const QVariantMap& r : rows)
        {
            if (const QString key = r.value(QStringLiteral("key")).toString(); m_chosen.contains(key))
            {
                m_cursor = m_anchor = key;
                break;
            }
        }
    }

    if (m_chosen.isEmpty() && !rows.isEmpty())
    {
        return choose(
            rows.first().value(QStringLiteral("key")).toString()); // the newest, so there is something to read
    }

    follow();
}

QString ScriptsDesk::nameOf(const QString& machine) const
{
    const QJsonObject m = m_core->machineById(machine);
    return m.isEmpty() ? machine.left(12) : MachinesModel::displayName(m);
}

int ScriptsDesk::state() const
{
    if (m_list.count() > 0)
    {
        return Shown;
    }

    if (!m_problem.isEmpty() && m_jobs.isEmpty())
    {
        return Failed;
    }

    if (!m_known)
    {
        return Loading;
    }

    return m_machine.isEmpty() && m_jobs.isEmpty() ? Empty : NoMatch;
}

QString ScriptsDesk::stale() const
{
    return m_problem.isEmpty() || m_jobs.isEmpty() ? QString() : AsOf::text(m_asOf);
}

QString ScriptsDesk::title() const
{
    switch (state())
    {
    case Loading:
        return tr("Loading");
    case Empty:
        return tr("No scripts yet");
    case NoMatch:
        return m_kind == Scripts ? tr("No script fits") : tr("Nothing fits");
    case Failed:
        return tr("The list can't be loaded");
    default:
        return {};
    }
}

QString ScriptsDesk::words() const
{
    return state() == Failed  ? m_problem
           : state() == Empty ? tr("What you run, and what each machine printed.")
                              : QString();
}

void ScriptsDesk::setKind(int kind)
{
    if (kind == m_kind || (kind != Scripts && kind != Everything))
    {
        return;
    }

    m_kind = kind;
    rebuild();
}

void ScriptsDesk::setSearch(const QString& s)
{
    if (s == m_search)
    {
        return;
    }

    m_search = s;
    rebuild();
}

QStringList ScriptsDesk::machines() const
{
    QStringList out{ tr("All machines") };

    for (const QJsonValue& m : m_core->client()->machines())
    {
        out << MachinesModel::displayName(m.toObject());
    }

    return out;
}

int ScriptsDesk::machine() const
{
    const QJsonArray all = m_core->client()->machines();
    for (int i = 0; i < all.size(); ++i)
    {
        if (all[i][u"id"].toString() == m_machine)
        {
            return i + 1;
        }
    }

    return m_machine.isEmpty() ? 0 : -1;
}

void ScriptsDesk::setMachine(int index)
{
    showMachine(index > 0 ? m_core->client()->machines().at(index - 1)[u"id"].toString() : QString());
}

void ScriptsDesk::showMachine(const QString& id)
{
    if (id == m_machine)
    {
        return;
    }

    ++m_round;
    m_machine = id;
    m_known = false;
    m_problem.clear();
    m_jobs = {};
    rebuild();

    if (m_onScreen)
    {
        fetch();
    }
}

void ScriptsDesk::clearFilters()
{
    m_kind = Everything;
    m_search.clear();
    m_machine.isEmpty() ? rebuild() : showMachine({});
}

// ---- which are chosen -----------------------------------------------------------------------------------------------

void ScriptsDesk::put(const QSet<QString>& keys, const QString& cursor)
{
    m_chosen = keys;
    m_cursor = cursor;
    QList<QVariantMap> rows = m_list.rows();

    for (QVariantMap& r : rows)
    {
        r[QStringLiteral("chosen")] = keys.contains(r.value(QStringLiteral("key")).toString());
    }

    m_list.put(rows);
    follow();
}

void ScriptsDesk::pick(const QString& key)
{
    const auto held = QGuiApplication::keyboardModifiers();
    if (held.testFlag(Qt::ShiftModifier))
    {
        extendTo(key);
    }
    else if (held.testFlag(Qt::ControlModifier))
    {
        toggle(key);
    }
    else
    {
        choose(key);
    }
}

void ScriptsDesk::choose(const QString& key)
{
    if (m_list.rowOf(key) < 0)
    {
        return;
    }

    m_anchor = key;
    put({ key }, key);
}

void ScriptsDesk::toggle(const QString& key)
{
    QSet<QString> keys = m_chosen;

    if (!keys.remove(key))
    {
        keys.insert(key);
    }

    m_anchor = key;
    put(keys, key);
}

void ScriptsDesk::extendTo(const QString& key)
{
    const int from = m_list.rowOf(m_anchor), to = m_list.rowOf(key);

    if (from < 0)
    {
        return choose(key);
    }

    QSet<QString> keys;

    for (int i = std::min(from, to); to >= 0 && i <= std::max(from, to); ++i)
    {
        keys.insert(m_list.rows()[i].value(QStringLiteral("key")).toString());
    }

    if (!keys.isEmpty())
    {
        put(keys, key);
    }
}

void ScriptsDesk::chooseAll()
{
    QSet<QString> keys;

    for (const QVariantMap& r : m_list.rows())
    {
        keys.insert(r.value(QStringLiteral("key")).toString());
    }

    put(keys, m_cursor);
}

QList<QJsonObject> ScriptsDesk::jobs() const
{
    QList<QJsonObject> out;

    for (const QJsonValue& j : m_jobs)
    {
        if (m_chosen.contains(keyOf(j.toObject())))
        {
            out << j.toObject();
        }
    }

    return out;
}

QJsonObject ScriptsDesk::job() const
{
    const auto all = jobs();
    return all.size() == 1 ? all.first() : QJsonObject();
}

// One chosen: its script and output. Several, or none: nobody's.
void ScriptsDesk::follow()
{
    const QJsonObject j = job();
    const QString command = j.value(u"command").toString();

    if (command != m_command)
    {
        m_command = command;
        forgetScript();
        fetchScript();
    }

    m_feed.show(command, j.value(u"machine").toString());
    m_feed.setJob(j);
    m_timer.setTopics(command.isEmpty()
                          ? QStringList{ QStringLiteral("commands") }
                          : QStringList{ QStringLiteral("commands"), QStringLiteral("command:") + command });
    fillChecks();
    emit changed();
}

QString ScriptsDesk::name() const
{
    return chosen() > 1 ? tr("%1 jobs").arg(jobs().size())
           : job().isEmpty()
               ? QString()
               : tr("%1 on %2")
                     .arg(m_core->scriptNames().describeJob(job()), nameOf(job().value(u"machine").toString()));
}

QString ScriptsDesk::status() const
{
    return job().isEmpty() ? QString() : ResultText::outcome(job());
}

int ScriptsDesk::tone() const
{
    return int(CommandOutput::toneOf(job()));
}

QString ScriptsDesk::about() const
{
    return CommandOutput::aboutText(job(), m_core->fleetTrust()->trust());
}

QString ScriptsDesk::whyNot() const
{
    return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator");
}

void ScriptsDesk::setTab(int tab)
{
    if (tab < Script || tab > Checks)
    {
        return;
    }

    m_tab = tab;
    emit changed();
}

// ---- stopping and pausing ------------------------------------------------------------------------------------------

// Pausing one job is undone with a click, so that alone is not asked about.
QVariantList ScriptsDesk::acts() const
{
    QVariantList out;

    const auto all = jobs();
    for (const Op op : kOps)
    {
        const auto n = JobControls::fit(op, all).size();
        const bool asks = op == Op::Stop || n > 1;
        const QString reach = all.size() < 2 || n == 0 ? QString()
                              : n == all.size()        ? QStringLiteral(" %1").arg(n)
                                                       : tr(" %1 of %2").arg(n).arg(all.size());
        out << QVariantMap
        {
            {
                "op",
                int(op)
            },
            {
                "text",
                JobControls::opText(op) + reach + (asks ? QStringLiteral("…") : QString())
            },
            {
                "on",
                n > 0 && whyNot().isEmpty()
            },
            {
                "why",
                !whyNot().isEmpty() ? whyNot() : actsNote()
            }
        };
    }

    return out;
}

QString ScriptsDesk::actsNote() const
{
    const auto all = jobs();

    if (all.size() < 2)
    {
        return JobControls::of(job()).note;
    }

    const bool any = std::any_of(std::begin(kOps), std::end(kOps),
                                 [&all](Op op)
                                 {
                                     return !JobControls::fit(op, all).isEmpty();
                                 });
    return any ? QString() : tr("None of these can be stopped or paused.");
}

void ScriptsDesk::act(int op)
{
    const Op which = Op(op);

    if (std::find(std::begin(kOps), std::end(kOps), which) == std::end(kOps) || !m_core->operatorOrSay())
    {
        return;
    }

    if (const auto fit = JobControls::fit(which, jobs()); !fit.isEmpty())
    {
        m_core->controlJobs(which, fit);
    }
}

void ScriptsDesk::showResults()
{
    if (!job().isEmpty())
    {
        m_core->resultsDesk()->open({ job().value(u"command").toString() });
    }
}

void ScriptsDesk::newScript()
{
    if (m_core->operatorOrSay())
    {
        m_core->scriptDesk()->open();
    }
}

void ScriptsDesk::edit()
{
    if (hasScript() && m_core->operatorOrSay())
    {
        m_core->scriptDesk()->openText({ m_language, m_body, ScriptDesk::originOf(m_command, m_source), m_whole });
    }
}

// ---- its script ------------------------------------------------------------------------------------------------------

void ScriptsDesk::forgetScript()
{
    ++m_scriptRound;
    m_gotScript = false;
    m_source = Source::None;
    m_body.clear();
    m_language.clear();
    m_settings.clear();
    m_sealed.clear();
    m_whole = {};
    m_noScript = m_command.isEmpty() ? QString() : tr("Loading");
    emit scriptChanged();
}

void ScriptsDesk::fetchScript()
{
    if (m_command.isEmpty())
    {
        return;
    }

    m_core->client()->poll(QStringLiteral("/admin/commands/%1/script").arg(m_command),
                           [this, self = QPointer(this), round = m_scriptRound](int status, const QJsonObject& body)
                           {
                               if (!self || round != m_scriptRound)
                               {
                                   return;
                               }

                               if (status == 200)
                               {
                                   return showScript(body, m_core->approvedScripts().find(m_command));
                               }

                               const QString message = body.value(u"message").toString();
                               m_noScript = !message.isEmpty() ? message
                                            : status == 0      ? tr("The fleet server can't be reached.")
                                                               : tr("The script can't be loaded.");
                               emit scriptChanged();
                           });
}

// What this console approved itself is believed over the server's copy.
void ScriptsDesk::showScript(const QJsonObject& answer, const std::optional<ApprovedScripts::Entry>& approvedHere)
{
    m_gotScript = true;
    m_source = ScriptOrigin::of(answer, approvedHere);
    m_whole = approvedHere && approvedHere->whole ? *approvedHere->whole
              : approvedHere                      ? fleet::Script()
                                                  : ScriptOrigin::script(answer.value(u"script").toObject());
    m_language = approvedHere ? approvedHere->interpreter : QString::fromStdString(m_whole.interpreter);
    m_body = approvedHere ? approvedHere->body.toUtf8() : QByteArray::fromStdString(m_whole.body);
    m_settings = m_whole.interpreter.empty() ? QString() : settingsText(m_whole);
    const QString removed = RemovedText::note(answer, tr("The command"));
    m_sealed = m_source == Source::None && answer.contains(u"sealed") ? QStringLiteral("no-key") : QString();
    m_noScript = m_source != Source::None || locked() ? QString()
                 : !removed.isEmpty()                 ? removed
                                                      : tr("This job is not a script.");
    fillChecks();
    emit scriptChanged();
}

int ScriptsDesk::sourceTone() const
{
    return int(m_source == Source::Console    ? Tone::Success
               : m_source == Source::Mismatch ? Tone::Danger
                                              : Tone::Warning);
}

QString ScriptsDesk::fingerprint() const
{
    return m_body.isEmpty() ? QString() : code_edit::ScriptText::fingerprint(m_body);
}

QString ScriptsDesk::settingsText(const fleet::Script& s)
{
    QStringList out{ QString::fromStdString(fleet::ScriptLanguages::displayName(s.interpreter)) }, args;

    for (const std::string& a : s.args)
    {
        args << (a.empty() || a.find(' ') != std::string::npos ? u'"' + QString::fromStdString(a) + u'"'
                                                               : QString::fromStdString(a));
    }

    if (!args.isEmpty())
    {
        out << tr("arguments: %1").arg(args.join(u' '));
    }

    out << tr("time limit %1 min").arg(s.timeoutSec / 60);
    return out.join(QStringLiteral(", "));
}

QList<QVariantMap> ScriptsDesk::checkRows(const fleet::Script& script, const QJsonObject& job)
{
    QHash<QString, QString> labels;

    for (const auto& k : CheckKinds::kinds())
    {
        labels.insert(k.id, k.label);
    }

    QList<QVariantMap> rows;
    const auto add = [&rows](const QString& name, const QString& what, const std::optional<bool>& pass)
    {
        rows << QVariantMap
        {
            {
                "key",
                QStringLiteral("%1 %2").arg(rows.size()).arg(name)
            },
            {
                "name",
                name
            },
            {
                "what",
                what
            },
            {
                "result",
                !pass   ? tr("Not known")
                : *pass ? tr("Passed")
                        : tr("Failed")
            },
            {
                "tone",
                int(!pass   ? Tone::Neutral
                    : *pass ? Tone::Success
                            : Tone::Danger)
            }
        };
    };

    QHash<QString, bool> said;

    for (const QJsonValue& c : job.value(u"checks").toArray())
    {
        if (c[u"pass"].isBool())
        {
            said.insert(c[u"name"].toString(), c[u"pass"].toBool());
        }
    }

    for (const fleet::ScriptCheck& c : script.checks)
    {
        const QString name = QString::fromStdString(c.name);

        QStringList what
        {
            labels.value(QString::fromStdString(fleet::Script::kindName(c.kind))), QString::fromStdString(c.value)
        };

        for (const std::string& a : c.args)
        {
            what << QString::fromStdString(a);
        }

        add(name, what.join(u' '), said.contains(name) ? std::optional(said.take(name)) : std::nullopt);
    }

    for (const QJsonValue& c : job.value(u"checks").toArray())
    {
        if (const QString name = c[u"name"].toString(); said.contains(name))
        {
            add(name, {}, said.take(name)); // its script can't be read here
        }
    }

    return rows;
}

void ScriptsDesk::fillChecks()
{
    m_checks.put(checkRows(m_whole, job()));
}

} // namespace updraft::fleet_ui
