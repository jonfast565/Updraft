#include "updraft/fleet_ui/SchedulesDesk.h"
#include "updraft/base/LocalTime.h"
#include "updraft/fleet_ui/AsOf.h"
#include "updraft/fleet_ui/JobControls.h"
#include "updraft/fleet_ui/MachinesModel.h"
#include "updraft/fleet_ui/ResultText.h"
#include "updraft/fleet_ui/SearchWords.h"
#include "updraft/qt_convert/QtJson.h"

namespace updraft::fleet_ui
{

using fleet::TaskSchedule;
using ui_style::Tone;
using Op = fleet::JobControl::Op;

namespace
{

constexpr Op kOps[] = { Op::Pause, Op::Resume, Op::Stop };

int count(const QJsonObject& schedule, const char* state)
{
    return schedule[u"machines"][QLatin1String(state)].toInt();
}

QString shortly(const QDateTime& t)
{
    return t.isValid() ? QLocale().toString(t.toLocalTime(), SchedulesDesk::tr("MMM d, HH:mm")) : QString();
}

QString shortly(const QString& iso)
{
    return shortly(QDateTime::fromString(iso, Qt::ISODate));
}

} // namespace

SchedulesDesk::SchedulesDesk(ConsoleCore* core, QObject* parent)
    : QObject(parent),
      m_core(core),
      m_timer(core->client()),
      m_feed(core->client()),
      m_list({ "text", "line", "tone", "when" }),
      m_facts({ "name", "value" }),
      m_runs({ "text", "line", "tone", "when" }),
      m_machines({ "text", "line", "tone", "marked" })
{
    m_timer.setInterval(kPollMs);
    m_timer.setTopics({ QStringLiteral("commands") });
    connect(&m_timer, &LiveTimer::timeout, this, &SchedulesDesk::poll);
    connect(core->client(), &QtFleetClient::commandsChanged, this,
            [this]
            {
                if (m_onScreen)
                {
                    poll();
                }
            });
    connect(core->client(), &QtFleetClient::machinesChanged, this, &SchedulesDesk::rebuildChosen); // their names
    connect(core->session(), &SessionController::changed, this, &SchedulesDesk::changed);
}

// ---- asking the server ---------------------------------------------------------------------------------------------

void SchedulesDesk::setShown(bool on)
{
    if (on == m_onScreen)
    {
        return;
    }

    m_onScreen = on;
    watch();
}

void SchedulesDesk::watch()
{
    if (!m_onScreen)
    {
        return m_timer.stop();
    }

    m_timer.start();
    poll();
}

void SchedulesDesk::poll()
{
    if (!m_core->client()->configured())
    {
        return;
    }

    fetchList(false);

    if (m_withEnded)
    {
        fetchList(true);
    }

    fetchChosen();
    m_feed.poll();
}

void SchedulesDesk::empty()
{
    ++m_round;
    m_active = m_over = {};
    m_times.clear();
    m_problem.clear();
    m_chosen.clear();
    forgetChosen();
    rebuild();
}

void SchedulesDesk::fetchList(bool ended)
{
    m_core->client()->poll(ended ? QStringLiteral("/admin/schedules?ended=1") : QStringLiteral("/admin/schedules"),
                           [this, self = QPointer(this), round = m_round, ended](int status, const QJsonObject& body)
                           {
                               if (self && round == m_round)
                               {
                                   takeList(ended, status, body);
                               }
                           });
}

QString SchedulesDesk::problemOf(int status, const QJsonObject& body)
{
    const QString message = body.value(u"message").toString();
    return status == 200       ? QString()
           : status == 0       ? tr("The fleet server can't be reached.")
           : message.isEmpty() ? tr("The server answered %1.").arg(status)
                               : message;
}

// What was there stays while the server can't answer, and says from when it is. Refused, nothing stays.
void SchedulesDesk::takeList(bool ended, int status, const QJsonObject& body)
{
    m_problem = problemOf(status, body);

    if (status == 0 || status >= 500)
    {
        return rebuild();
    }

    (ended ? m_over : m_active) = Answer
    {
        body.value(u"schedules").toArray(),
        status == 200
    };
    m_asOf = QDateTime::currentDateTimeUtc();
    rebuild();
}

void SchedulesDesk::fetchChosen()
{
    if (m_chosen.isEmpty())
    {
        return;
    }

    const auto ask = [this](const char* what, QJsonArray SchedulesDesk::* into)
    {
        m_core->client()->poll(
            QStringLiteral("/admin/commands/%1/%2").arg(m_chosen, QLatin1String(what)),
            [this, self = QPointer(this), round = m_detailRound, what, into](int status, const QJsonObject& body)
            {
                if (!self || round != m_detailRound)
                {
                    return;
                }

                m_detailProblem = problemOf(status, body);
                m_detailKnown = true;

                if (status == 200)
                {
                    this->*into = body.value(QLatin1String(what)).toArray();
                }

                rebuildChosen();
            });
    };

    ask("runs", &SchedulesDesk::m_runRows);
    ask("machines", &SchedulesDesk::m_machineRows);
}

// ---- the list ------------------------------------------------------------------------------------------------------

// Worked out once: a rule in words can stand for a year of days.
const std::optional<SchedulesDesk::Read>& SchedulesDesk::timesOf(const QJsonObject& schedule) const
{
    const QString id = schedule.value(u"id").toString();

    if (const auto it = m_times.constFind(id); it != m_times.constEnd())
    {
        return *it;
    }

    std::optional<Read> out;

    const auto issued = base::Time::parseIso(schedule.value(u"issued").toString().toStdString());
    Read r;
    std::string why;
    if (issued && TaskSchedule::read(QtJson::fromQt(schedule.value(u"schedule").toObject()), *issued, &r.times, &why))
    {
        r.issued = *issued;
        out = std::move(r);
    }

    return *m_times.insert(id, std::move(out));
}

QString SchedulesDesk::wordsOf(const QJsonObject& schedule) const
{
    const auto& read = timesOf(schedule);
    return read ? QString::fromStdString(read->times.describe()) : tr("Times this console can't read: update it");
}

QString SchedulesDesk::nextOf(const QJsonObject& schedule) const
{
    const auto& read = timesOf(schedule);

    if (!read || !schedule.value(u"active").toBool())
    {
        return {};
    }

    const auto next = read->times.next(base::Time::now(), read->issued);
    return next ? shortly(QString::fromStdString(base::Time::toIso(*next))) : QString();
}

CommandsDesk::State SchedulesDesk::stateOf(const QJsonObject& s)
{
    const int scheduled = count(s, "scheduled"), paused = count(s, "paused"), holding = scheduled + paused;

    if (s.value(u"active").toBool())
    {
        if (holding == 0)
        {
            return { tr("Waiting for its machines"), Tone::Accent };
        }

        if (scheduled == 0)
        {
            return { tr("Paused"), Tone::Warning };
        }

        return paused > 0 ? CommandsDesk::State{ tr("Paused on %1 of %2").arg(paused).arg(holding), Tone::Warning }
                          : CommandsDesk::State{ tr("Active"), Tone::Success };
    }

    const int stopped = count(s, "stopped"), ended = count(s, "ended"), refused = count(s, "refused");

    if (ended + holding == 0 && stopped > 0)
    {
        return { tr("Stopped"), Tone::Neutral };
    }

    if (ended + holding + stopped == 0)
    {
        return refused > 0 ? CommandsDesk::State{ tr("Refused"), Tone::Danger }
                           : CommandsDesk::State{ tr("No machine took it"), Tone::Neutral };
    }

    return { tr("Ended"), Tone::Neutral };
}

void SchedulesDesk::putRow(const QJsonObject& s, QList<QVariantMap>* rows) const
{
    const CommandsDesk::State at = stateOf(s);
    const QString line = tr("%1 · %2").arg(at.text, wordsOf(s)), name = s.value(u"name").toString();

    if (!SearchWords(m_search).in(name + u' ' + line))
    {
        return;
    }

    *rows << QVariantMap
    {
        {
            "key",
            s.value(u"id").toString()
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
            int(at.tone)
        },
        {
            "when",
            nextOf(s)
        }
    };
}

void SchedulesDesk::rebuild()
{
    QList<QVariantMap> rows;

    for (const QJsonValue& v : m_active.rows)
    {
        putRow(v.toObject(), &rows);
    }

    if (m_withEnded)
    {
        for (const QJsonValue& v : m_over.rows)
        {
            putRow(v.toObject(), &rows);
        }
    }

    m_list.put(rows);

    const bool waits = m_withEnded && !m_over.known; // the chosen one may be among those
    if (m_list.rowOf(m_chosen) < 0 && !waits)
    {
        const QString first = rows.isEmpty() ? QString() : rows.first().value(QStringLiteral("key")).toString();
        if (first != m_chosen)
        {
            return choose(first);
        }
    }

    rebuildChosen();
}

int SchedulesDesk::state() const
{
    if (m_list.count() > 0)
    {
        return Shown;
    }

    const bool some = !m_active.rows.isEmpty() || (m_withEnded && !m_over.rows.isEmpty());
    if (some)
    {
        return NoMatch;
    }

    if (!m_problem.isEmpty())
    {
        return Failed;
    }

    return m_active.known && (!m_withEnded || m_over.known) ? Empty : Loading;
}

QString SchedulesDesk::emptyTitle() const
{
    static const QHash<int, QString> titles
    {
        {
            Loading,
            tr("Loading")
        },
        {
            Empty,
            tr("No script runs by itself")
        },
        {
            NoMatch,
            tr("Nothing fits")
        },
        {
            Failed,
            tr("The schedules can't be loaded")
        }
    };

    return titles.value(state());
}

QString SchedulesDesk::emptyWords() const
{
    return state() == Failed  ? m_problem
           : state() == Empty ? tr("Choose “On a schedule” when you send a script.")
                              : QString();
}

QString SchedulesDesk::stale() const
{
    return m_problem.isEmpty() || m_list.count() == 0 ? QString() : AsOf::text(m_asOf);
}

void SchedulesDesk::setSearch(const QString& s)
{
    if (s == m_search)
    {
        return;
    }

    m_search = s;
    rebuild();
}

void SchedulesDesk::setEnded(bool on)
{
    if (on == m_withEnded)
    {
        return;
    }

    m_withEnded = on;

    if (on && m_onScreen && m_core->client()->configured())
    {
        fetchList(true);
    }

    rebuild();
}

void SchedulesDesk::open(const QString& id)
{
    m_search.clear();
    m_withEnded = true; // it may have ended since
    m_over.known = false;
    choose(id);

    if (m_onScreen)
    {
        poll();
    }
}

// ---- the chosen one ------------------------------------------------------------------------------------------------

QJsonObject SchedulesDesk::one() const
{
    for (const QJsonArray& all : { m_active.rows, m_over.rows })
    {
        for (const QJsonValue& v : all)
        {
            if (v[u"id"].toString() == m_chosen)
            {
                return v.toObject();
            }
        }
    }

    return {};
}

void SchedulesDesk::forgetChosen()
{
    ++m_detailRound;
    m_runRows = m_machineRows = {};
    m_marked.clear();
    m_run.clear();
    m_detailProblem.clear();
    m_detailKnown = false;
}

void SchedulesDesk::choose(const QString& id)
{
    if (id == m_chosen)
    {
        return;
    }

    m_chosen = id;
    forgetChosen();
    m_timer.setTopics(id.isEmpty() ? QStringList{ QStringLiteral("commands") }
                                   : QStringList{ QStringLiteral("commands"), QStringLiteral("command:") + id });

    if (m_onScreen && m_core->client()->configured())
    {
        fetchChosen();
    }

    rebuildChosen();
}

void SchedulesDesk::rebuildChosen()
{
    putFacts();
    putMachines();
    putRuns();
    emit changed();
}

QString SchedulesDesk::nameOf(const QString& machine) const
{
    const QJsonObject m = m_core->machineById(machine);
    return m.isEmpty() ? machine.left(12) : MachinesModel::displayName(m);
}

void SchedulesDesk::putFacts()
{
    const QJsonObject s = one();
    QList<QVariantMap> facts;
    const auto fact = [&facts](const char* key, const QString& name, const QString& value)
    {
        if (!value.isEmpty())
        {
            facts << QVariantMap
            {
                {
                    "key",
                    QLatin1String(key)
                },
                {
                    "name",
                    name
                },
                {
                    "value",
                    value
                }
            };
        }
    };

    if (!s.isEmpty())
    {
        fact("times", tr("Runs"), wordsOf(s));

        if (const QString next = nextOf(s); !next.isEmpty())
        {
            fact("next", tr("Next run"), tr("%1, by each machine's clock").arg(next));
        }

        fact("last", tr("Last run"), shortly(s.value(u"last_run").toString()));

        const auto& read = timesOf(s);
        if (read && read->times.kind != TaskSchedule::Kind::Once)
        {
            const auto day = base::LocalTime::addDays(base::LocalTime::fromUtc(read->times.until),
                                                      -1); // `until` is the first moment after it
            fact("until", tr("Last day"), QLocale().toString(QDate(day.year, day.month, day.day), tr("MMM d, yyyy")));
        }

        fact("for", tr("For"), CommandsDesk::whom(s, m_core->client()->machines()));
        const auto& trust = m_core->fleetTrust()->trust().file();
        const Account* by = trust ? trust->find(s.value(u"account").toString().toStdString()) : nullptr;
        fact("by", tr("Approved by"), by ? QString::fromStdString(by->name()) : QString());
    }

    m_facts.put(facts);
}

QString SchedulesDesk::caution() const
{
    const int failed = one()[u"last"][u"failed"].toInt();
    return failed == 0   ? QString()
           : failed == 1 ? tr("The latest run failed on 1 machine.")
                         : tr("The latest run failed on %1 machines.").arg(failed);
}

QStringList SchedulesDesk::tabs() const
{
    return { tr("Runs"), m_machineRows.isEmpty() ? tr("Machines") : tr("Machines (%1)").arg(m_machineRows.size()) };
}

void SchedulesDesk::setTab(int tab)
{
    if (tab == m_tab || (tab != Runs && tab != Machines))
    {
        return;
    }

    m_tab = tab;
    emit changed();
}

QString SchedulesDesk::blank() const
{
    if (m_tab == Runs ? m_runs.count() > 0 : m_machines.count() > 0)
    {
        return {};
    }

    if (!m_detailProblem.isEmpty())
    {
        return m_detailProblem;
    }

    if (!m_detailKnown)
    {
        return tr("Loading");
    }

    return m_tab == Runs ? tr("It has not run yet.") : tr("No machine has answered yet.");
}

// ---- its runs ------------------------------------------------------------------------------------------------------

void SchedulesDesk::putRuns()
{
    QList<QVariantMap> rows;

    for (const QJsonValue& v : m_runRows)
    {
        const QJsonObject r = v.toObject();
        const QString machine = r.value(u"machine").toString(), began = r.value(u"started").toString();
        rows << QVariantMap
        {
            {
                "key",
                r.value(u"command").toString() + u'@' + machine
            },
            {
                "text",
                nameOf(machine)
            },
            {
                "line",
                ResultText::outcome(r)
            },
            {
                "tone",
                int(CommandOutput::toneOf(r))
            },
            {
                "when",
                shortly(began.isEmpty() ? r.value(u"received").toString() : began)
            }
        };
    }

    m_runs.put(rows);

    if (m_runs.rowOf(m_run) < 0)
    {
        m_run = rows.isEmpty() ? QString() : rows.first().value(QStringLiteral("key")).toString();
    }

    const QJsonObject r = runOf(m_run);
    m_feed.show(r.value(u"command").toString(), r.value(u"machine").toString());
    m_feed.setJob(r);
}

QJsonObject SchedulesDesk::runOf(const QString& key) const
{
    for (const QJsonValue& v : m_runRows)
    {
        if (!key.isEmpty() && v[u"command"].toString() + u'@' + v[u"machine"].toString() == key)
        {
            return v.toObject();
        }
    }

    return {};
}

void SchedulesDesk::chooseRun(const QString& key)
{
    if (key == m_run || m_runs.rowOf(key) < 0)
    {
        return;
    }

    m_run = key;
    putRuns();
    emit changed();
}

QString SchedulesDesk::about() const
{
    return CommandOutput::aboutText(runOf(m_run), m_core->fleetTrust()->trust());
}

// ---- its machines, and what is done with it on them -----------------------------------------------------------------

void SchedulesDesk::putMachines()
{
    QList<QVariantMap> rows;
    QSet<QString> there;

    for (const QJsonValue& v : m_machineRows)
    {
        const QJsonObject m = v.toObject();
        const QString id = m.value(u"machine").toString(), code = m.value(u"code").toString();
        there.insert(id);

        const Tone tone = code == u"task-paused"                         ? Tone::Warning
                          : code == u"scheduled"                         ? Tone::Success
                          : m.value(u"outcome").toString() == u"applied" ? Tone::Neutral
                                                                         : Tone::Danger;
        rows << QVariantMap
        {
            {
                "key",
                id
            },
            {
                "text",
                nameOf(id)
            },
            {
                "line",
                ResultText::outcome(m)
            },
            {
                "tone",
                int(tone)
            },
            {
                "marked",
                m_marked.contains(id)
            }
        };
    }

    m_marked.intersect(there);
    m_machines.put(rows);
}

void SchedulesDesk::toggle(const QString& machine)
{
    if (m_machines.rowOf(machine) < 0)
    {
        return;
    }

    if (!m_marked.remove(machine))
    {
        m_marked.insert(machine);
    }

    putMachines();
    emit changed();
}

void SchedulesDesk::toggleAll()
{
    const bool all = m_marked.size() == m_machines.count();
    m_marked.clear();

    if (!all)
    {
        for (const QVariantMap& r : m_machines.rows())
        {
            m_marked.insert(r.value(QStringLiteral("key")).toString());
        }
    }

    putMachines();
    emit changed();
}

QList<QJsonObject> SchedulesDesk::jobs() const
{
    QList<QJsonObject> out;

    for (const QJsonValue& v : m_machineRows)
    {
        QJsonObject m = v.toObject();

        if (!m_marked.isEmpty() && !m_marked.contains(m.value(u"machine").toString()))
        {
            continue;
        }

        m.insert(QStringLiteral("command"), m_chosen);
        m.insert(QStringLiteral("action"), QStringLiteral("run-script"));
        m.insert(QStringLiteral("subject"), title());
        out << m;
    }

    return out;
}

QString SchedulesDesk::whyNot() const
{
    return m_core->session()->gate()->may("operator") ? QString() : m_core->session()->gate()->why("operator");
}

// Pausing it on one machine is undone with a click, so that alone is not asked about.
QVariantList SchedulesDesk::acts() const
{
    QVariantList out;

    const auto all = jobs();
    for (const Op op : kOps)
    {
        const auto n = JobControls::fit(op, all).size();
        const bool asks = op == Op::Stop || n > 1;
        const QString why = !whyNot().isEmpty() ? whyNot()
                            : op == Op::Resume  ? tr("It is paused on none of them.")
                            : op == Op::Pause   ? tr("It is active on none of them.")
                                                : tr("It runs on none of them.");
        out << QVariantMap
        {
            {
                "op",
                int(op)
            },
            {
                "text",
                JobControls::opText(op) +
                    (all.size() > 1 && n > 0 ? tr(" on %1").arg(n) : QString()) +
                    (asks ? QStringLiteral("…") : QString())
            },
            {
                "on",
                n > 0 && whyNot().isEmpty()
            },
            {
                "why",
                why
            }
        };
    }

    return out;
}

QString SchedulesDesk::note() const
{
    const QJsonObject s = one();

    if (s.isEmpty())
    {
        return {};
    }

    if (!whyNot().isEmpty())
    {
        return whyNot();
    }

    const int silent = count(s, "silent");

    if (s.value(u"open").toBool())
    {
        const QString until = shortly(s.value(u"expires").toString());
        return silent == 1 ? tr("1 machine hasn't answered. It can still take it until %1, and only then be stopped.")
                                 .arg(until)
               : silent > 1
                   ? tr("%1 machines haven't answered. They can still take it until %2, and only then be stopped.")
                         .arg(silent)
                         .arg(until)
                   : tr("Machines that haven't answered can still take it until %1.").arg(until);
    }

    if (silent == 0)
    {
        return s.value(u"active").toBool() ? QString() : tr("It runs nowhere any more.");
    }

    return silent == 1 ? tr("1 machine never answered: it doesn't run there.")
                       : tr("%1 machines never answered: it doesn't run there.").arg(silent);
}

void SchedulesDesk::act(int op)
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

void SchedulesDesk::sendAgain()
{
    if (!m_chosen.isEmpty() && m_core->operatorOrSay())
    {
        m_core->pushAgain()->again(m_chosen);
    }
}

} // namespace updraft::fleet_ui
