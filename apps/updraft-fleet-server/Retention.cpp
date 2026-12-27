#include "Retention.h"
#include "AdminTermStore.h"
#include "HelpStore.h"
#include "MachineChanges.h"

#include <algorithm>
#include <chrono>
#include <set>

using updraft::base::Json;
using updraft::base::Time;
using updraft::base::TimePoint;
using updraft::fleet::Removed;

namespace
{

// A result after which nothing more follows, as CommandQueue reports it. Every other state (started, queued, or one
// this server does not know yet) counts as unfinished.
const std::string kResultEnded = "(COALESCE(r.final, 0) = 1 OR r.outcome <> 'applied')";

} // namespace

Json Retention::Counts::toJson() const
{
    Json o
    {
        Json::Object{}
    };

    const std::pair<const char*, std::int64_t> fields[] =
    {
        {
            "outputs",
            outputs
        },
        {
            "output_bytes",
            outputBytes
        },
        {
            "commands",
            commands
        },
        {
            "results",
            results
        },
        {
            "installs",
            installs
        },
        {
            "reports",
            reports
        },
        {
            "audit",
            audit
        },
        {
            "changes",
            changes
        },
        {
            "help",
            help
        },
        {
            "over_cap_bytes",
            overCapBytes
        }
    };

    for (const auto& [name, n] : fields)
    {
        if (n > 0)
        {
            o.set(name, n);
        }
    }

    return o;
}

void Retention::prepareStorage(updraft::db::Database& db)
{
    if (db.engine() != updraft::db::Engine::Sqlite)
    {
        return; // PostgreSQL's autovacuum reuses the space
    }

    const auto tables = db.queryRow("SELECT COUNT(*) FROM sqlite_master");
    if (!tables || tables->integer(0) > 0)
    {
        return;
    }

    db.execute("PRAGMA auto_vacuum = INCREMENTAL");
    db.execute("VACUUM"); // makes the setting take hold; the file is still empty
}

bool Retention::createTables(std::string* err) const
{
    bool ok = m_removed.createTables(err);

    if (!ok)
    {
        return false;
    }

    // size comes after the text in a row, so sums over the table would read all of it; these answer from the index
    if (m_policy.removesOutput())
    {
        ok = m_db.execute(
            "CREATE INDEX IF NOT EXISTS idx_output_size ON command_output(command, machine, received, size)");
    }

    if (ok && RetentionPolicy::limited(m_policy.reportsDays))
    {
        ok = m_db.execute("CREATE INDEX IF NOT EXISTS idx_reports_machine ON reports(machine, product, id)");
    }

    if (ok && RetentionPolicy::limited(m_policy.commandsDays))
    {
        ok = m_db.execute("CREATE INDEX IF NOT EXISTS idx_installs_log ON install_logs(log, state)");
    }

    // what is removed should be gone from the file too, not only unlinked
    if (ok && m_policy.removesAnything() && m_db.engine() == updraft::db::Engine::Sqlite)
    {
        m_db.execute("PRAGMA secure_delete = ON");
    }

    if (!ok && err)
    {
        *err = m_db.lastError();
    }

    return ok;
}

// Commands go before install logs: a command's install log is what says it has ended.
const std::vector<Retention::Phase>& Retention::phases()
{
    static const std::vector<Phase> all =
    {
        &Retention::agedOutput, &Retention::cappedOutput, &Retention::commands, &Retention::orphanResults,
        &Retention::installs, &Retention::reports, &Retention::audit, &Retention::changes, &Retention::help,
        &Retention::markers, &Retention::freeSpace
    };

    return all;
}

void Retention::restart(TimePoint now)
{
    m_running = true;
    m_phase = 0;
    m_now = now;
    m_stamp = Time::toIso(now);
    m_error.clear();
    m_counts = {};
    m_logs.clear();
    m_logId.clear();
    m_logMachine.clear();
    m_resultCommand.clear();
    m_resultMachine.clear();
    m_reportId = 0;
}

std::string Retention::cutoff(int days) const
{
    return Time::toIso(m_now - std::chrono::days(days));
}

std::int64_t Retention::fail()
{
    m_error = m_db.lastError();
    return -1;
}

bool Retention::step(TimePoint now)
{
    if (!m_policy.removesAnything())
    {
        return false;
    }

    if (!m_running)
    {
        restart(now);
    }

    const std::int64_t done = (this->*phases()[m_phase])();

    if (done > 0)
    {
        return true;
    }

    ++m_phase;
    m_running = done == 0 && m_phase < phases().size();
    return m_running;
}

// ---- output ---------------------------------------------------------------------------------------------------------

// SQL for a log whose job or install never ended but whose command has expired, and of which nothing was heard for the
// whole age. A state other than running or waiting may be a pause, which gets its longest length on top.
// Parameters: now, the age's cutoff (twice), the cutoff with a pause on top.
std::string Retention::givenUp()
{
    return "(NOT EXISTS (SELECT 1 FROM commands c WHERE c.id = o.command AND c.expires >= ?) "
           "AND NOT EXISTS (SELECT 1 FROM install_logs l WHERE l.machine = o.machine AND l.log = o.command AND l.updated >= ?) "
           "AND NOT EXISTS (SELECT 1 FROM command_results r WHERE r.command = o.command AND r.machine = o.machine AND (r.received >= ? "
           "OR (COALESCE(r.code, '') NOT IN ('', 'started', 'queued') AND r.received >= ?))))";
}

// SQL for a log nothing more will be written to. One that no command or install claims has no end to wait for: a day
// without a new chunk will do. Parameter: the cutoff of that day.
std::string Retention::ended()
{
    return "(NOT EXISTS (SELECT 1 FROM install_logs l WHERE l.machine = o.machine AND l.log = o.command AND l.state = 'running') "
           "AND (EXISTS (SELECT 1 FROM command_results r WHERE r.command = o.command AND r.machine = o.machine AND " +
           kResultEnded +
           ") "
           "OR EXISTS (SELECT 1 FROM install_logs l WHERE l.machine = o.machine AND l.log = o.command) "
           "OR (MAX(o.received) < ? AND NOT EXISTS (SELECT 1 FROM commands c WHERE c.id = o.command))))";
}

// The next logs in key order, the aged ones among them put into m_logs; how many were looked at, 0 at the end. A walk, so
// that no step looks at every log.
std::int64_t Retention::findAgedLogs()
{
    const int days = *m_policy.outputDays;
    const std::string before = cutoff(days);
    const auto rows = m_db.query(
        "SELECT o.command, o.machine, SUM(o.size), MAX(o.received), CASE WHEN " + ended() +
            " THEN 1 ELSE 0 END, CASE WHEN " + givenUp() +
            " THEN 1 ELSE 0 END FROM command_output o WHERE (o.command, o.machine) > (?, ?) GROUP BY o.command, o.machine "
            "ORDER BY o.command, o.machine LIMIT ?",
        { cutoff(1), m_stamp, before, before, cutoff(days + kLongestPauseDays), m_logId, m_logMachine, kRows });

    if (!rows)
    {
        return -1;
    }

    if (rows->empty())
    {
        return 0;
    }

    for (const updraft::db::Row& q : *rows)
    {
        if (q.text(3) < before && (q.integer(4) != 0 || q.integer(5) != 0))
        {
            m_logs.push_back({ q.text(0), q.text(1), q.integer(2), q.text(3), q.integer(4) != 0 });
        }
    }

    m_logId = rows->back().text(0);
    m_logMachine = rows->back().text(1);
    return std::int64_t(rows->size());
}

// As many of the oldest ended logs, whole, as it takes to free `excess` bytes.
bool Retention::findOldestLogs(std::int64_t excess)
{
    const auto rows = m_db.query(
        "SELECT o.command, o.machine, SUM(o.size), MAX(o.received) FROM command_output o GROUP BY o.command, o.machine HAVING " +
            ended() + " ORDER BY MAX(o.received), o.command, o.machine LIMIT ?",
        { cutoff(1), kRows });

    if (!rows)
    {
        return false;
    }

    std::int64_t freed = 0;
    for (const updraft::db::Row& q : *rows)
    {
        if (freed >= excess)
        {
            break;
        }

        m_logs.push_back({ q.text(0), q.text(1), q.integer(2), q.text(3) });
        freed += q.integer(2);
    }

    std::reverse(m_logs.begin(), m_logs.end()); // removeLogs takes from the back
    return true;
}

// Up to kOutputRows chunks of the chosen logs. The marker goes in with a log's first batch, so a half-removed log
// already says so.
std::int64_t Retention::removeLogs(const Removed& why)
{
    updraft::db::Transaction tx(m_db);
    std::int64_t left = kOutputRows;
    Counts counts = m_counts;
    std::vector<Log> logs = m_logs;

    while (left > 0 && !logs.empty())
    {
        const Log log = logs.back();
        Removed marker = why;
        marker.unfinished = log.ended ? 0 : 1;

        if (!m_removed.mark(RemovedData::Kind::Output, log.id, log.machine, marker, log.last) ||
            !m_db.execute("DELETE FROM command_output WHERE command = ? AND machine = ? AND seq IN "
                          "(SELECT seq FROM command_output WHERE command = ? AND machine = ? ORDER BY seq LIMIT ?)",
                          { log.id, log.machine, log.id, log.machine, left }))
        {
            return fail();
        }

        const std::int64_t gone = m_db.changes();

        if (gone < left)
        { // that was the rest of it
            logs.pop_back();
            ++counts.outputs;
            counts.outputBytes += log.bytes;
        }

        left -= std::max<std::int64_t>(gone, 1);
    }

    if (!tx.commit())
    {
        return fail();
    }

    m_logs = std::move(logs);
    m_counts = counts;
    return 1;
}

std::int64_t Retention::agedOutput()
{
    if (!RetentionPolicy::limited(m_policy.outputDays))
    {
        return 0;
    }

    if (m_logs.empty())
    {
        const std::int64_t seen = findAgedLogs();

        if (seen < 0)
        {
            return fail();
        }

        if (m_logs.empty())
        {
            return seen;
        }
    }

    return removeLogs({ m_stamp, Removed::Reason::Age, *m_policy.outputDays });
}

std::int64_t Retention::cappedOutput()
{
    if (!m_policy.capped())
    {
        return 0;
    }

    if (m_logs.empty())
    {
        const auto total = m_db.queryRow("SELECT COALESCE(SUM(size), 0) FROM command_output");

        if (!total)
        {
            return fail();
        }

        const std::int64_t excess = total->integer(0) - *m_policy.outputCapBytes;

        if (excess <= 0)
        {
            return 0;
        }

        if (!findOldestLogs(excess))
        {
            return fail();
        }

        if (m_logs.empty())
        {
            m_counts.overCapBytes = excess;
            return 0;
        }
    }

    return removeLogs({ m_stamp, Removed::Reason::Cap, *m_policy.outputCapBytes });
}

// ---- commands and what agents said about them -----------------------------------------------------------------------

// Expired, and nothing heard of it since for the whole age: no result, no install log, no output (what the sweep already took
// counts by when it was written). Whether machines finished does not matter here; the marker says how many did not.
std::int64_t Retention::commands()
{
    if (!RetentionPolicy::limited(m_policy.commandsDays))
    {
        return 0;
    }

    const std::string before = cutoff(*m_policy.commandsDays);
    const auto rows = m_db.query(
        "SELECT c.id, c.action, c.targets FROM commands c WHERE c.expires < ? AND c.received < ? AND COALESCE(c.runs_until, '') < ? AND c.serial < (SELECT MAX(serial) FROM commands) "
        "AND NOT EXISTS (SELECT 1 FROM command_results r WHERE r.command = c.id AND r.received >= ?) "
        "AND NOT EXISTS (SELECT 1 FROM install_logs l WHERE l.log = c.id AND l.updated >= ?) "
        "AND NOT EXISTS (SELECT 1 FROM removed_data d WHERE d.kind = 'output' AND d.id = c.id AND d.last_active >= ?) "
        "AND NOT EXISTS (SELECT 1 FROM command_output o WHERE o.command = c.id) ORDER BY c.serial LIMIT 50",
        { before, before, before, before, before, before });

    if (!rows)
    {
        return fail();
    }

    if (rows->empty())
    {
        return 0;
    }

    updraft::db::Transaction tx(m_db);

    for (const updraft::db::Row& q : *rows)
    {
        if (!removeCommand(q.text(0), q.text(1), Json::parse(q.text(2)).value_or(Json())))
        {
            return fail();
        }
    }

    if (!tx.commit())
    {
        return fail();
    }

    m_counts.commands += std::int64_t(rows->size());
    return std::int64_t(rows->size());
}

// An install or rollback without a final result ends with its install log; the other actions of older agents answered
// once, with no code. A named machine that never answered did not finish either; how many "everyone" was is not known.
bool Retention::removeCommand(const std::string& id, const std::string& action, const Json& targets)
{
    const auto results = m_db.query(
        "SELECT r.machine, CASE WHEN " + kResultEnded +
            " OR (COALESCE(r.code, '') = '' AND ? NOT IN ('install', 'rollback')) "
            "OR EXISTS (SELECT 1 FROM install_logs l WHERE l.machine = r.machine AND l.log = r.command AND l.state <> 'running') THEN 1 ELSE 0 END "
            "FROM command_results r WHERE r.command = ?",
        { action, id });

    if (!results)
    {
        return false;
    }

    Removed why{ m_stamp, Removed::Reason::Age, *m_policy.commandsDays, 0, !results->empty() };
    std::set<std::string> answered;

    for (const updraft::db::Row& r : *results)
    {
        answered.insert(r.text(0));
        why.unfinished += r.integer(1) == 0;
    }

    for (const Json& m : targets["machines"].array())
    {
        why.unfinished += !answered.contains(m.asString());
    }

    return m_removed.mark(RemovedData::Kind::Command, id, {}, why, m_stamp) &&
           m_db.execute("DELETE FROM commands WHERE id = ?", { id });
}

// Results whose command is gone, or that never had one here, and old runs of scheduled scripts. A walk in key order, so no step reads the whole table.
std::int64_t Retention::orphanResults()
{
    if (!RetentionPolicy::limited(m_policy.commandsDays))
    {
        return 0;
    }

    const auto rows = m_db.query(
        "SELECT r.command, r.machine, CASE WHEN r.received < ? AND NOT EXISTS (SELECT 1 FROM commands c WHERE c.id = r.command) THEN 1 ELSE 0 END "
        "FROM command_results r WHERE (r.command, r.machine) > (?, ?) ORDER BY r.command, r.machine LIMIT ?",
        { cutoff(*m_policy.commandsDays), m_resultCommand, m_resultMachine, kRows });

    if (!rows)
    {
        return fail();
    }

    if (rows->empty())
    {
        return 0;
    }

    updraft::db::Transaction tx(m_db);
    std::int64_t gone = 0;

    for (const updraft::db::Row& q : *rows)
    {
        if (q.integer(2) == 0)
        {
            continue;
        }

        if (!m_db.execute("DELETE FROM command_results WHERE command = ? AND machine = ?", { q.text(0), q.text(1) }))
        {
            return fail();
        }

        ++gone;
    }

    if (!tx.commit())
    {
        return fail();
    }

    m_resultCommand = rows->back().text(0);
    m_resultMachine = rows->back().text(1);
    m_counts.results += gone;
    return std::int64_t(rows->size());
}

// An install log's entry, once its text is gone and no stored command needs it to know that it ended. One still "running"
// after the whole age was given up.
std::int64_t Retention::installs()
{
    if (!RetentionPolicy::limited(m_policy.reportsDays))
    {
        return 0;
    }

    const auto rows = m_db.query(
        "SELECT l.machine, l.log, l.state, l.updated FROM install_logs l WHERE l.updated < ? AND NOT EXISTS (SELECT 1 FROM commands c WHERE c.id = l.log) "
        "AND NOT EXISTS (SELECT 1 FROM command_output o WHERE o.command = l.log AND o.machine = l.machine) ORDER BY l.machine, l.log LIMIT ?",
        { cutoff(*m_policy.reportsDays), kRows });

    if (!rows)
    {
        return fail();
    }

    if (rows->empty())
    {
        return 0;
    }

    updraft::db::Transaction tx(m_db);

    for (const updraft::db::Row& q : *rows)
    {
        if (!m_removed.mark(
                RemovedData::Kind::Install, q.text(1), q.text(0),
                { m_stamp, Removed::Reason::Age, *m_policy.reportsDays, std::int64_t(q.text(2) == "running") },
                q.text(3)) ||
            !m_db.execute("DELETE FROM install_logs WHERE machine = ? AND log = ?", { q.text(0), q.text(1) }))
        {
            return fail();
        }
    }

    if (!tx.commit())
    {
        return fail();
    }

    m_counts.installs += std::int64_t(rows->size());
    return std::int64_t(rows->size());
}

// ---- reports, the record, markers -----------------------------------------------------------------------------------

// Oldest first, up to the first one young enough. A machine without a snapshot is shown by its reports, so its newest one
// and its newest success stay, per product; not those of a machine that was forgotten.
std::int64_t Retention::reports()
{
    if (!RetentionPolicy::limited(m_policy.reportsDays))
    {
        return 0;
    }

    const std::string before = cutoff(*m_policy.reportsDays);
    const auto rows = m_db.query(
        "SELECT r.id, r.received, CASE WHEN r.machine IN (SELECT machine FROM forgotten_machines) OR EXISTS (SELECT 1 FROM reports n WHERE n.machine = r.machine AND n.product = r.product AND n.id > r.id) "
        "AND (r.outcome <> 'succeeded' OR EXISTS (SELECT 1 FROM reports n WHERE n.machine = r.machine AND n.product = r.product AND n.id > r.id AND n.outcome = 'succeeded')) "
        "THEN 1 ELSE 0 END FROM reports r WHERE r.id > ? ORDER BY r.id LIMIT ?",
        { m_reportId, kRows });

    if (!rows)
    {
        return fail();
    }

    updraft::db::Transaction tx(m_db);
    std::int64_t seen = 0, gone = 0;

    for (const updraft::db::Row& q : *rows)
    {
        if (q.text(1) >= before)
        {
            break;
        }

        ++seen;
        m_reportId = q.integer(0);

        if (q.integer(2) == 0)
        {
            continue;
        }

        if (!m_db.execute("DELETE FROM reports WHERE id = ?", { q.integer(0) }))
        {
            return fail();
        }

        ++gone;
    }

    if (!tx.commit())
    {
        return fail();
    }

    m_counts.reports += gone;
    return seen;
}

// The newest entry always stays: ids are handed out from it, and readers page by id.
std::int64_t Retention::audit()
{
    if (!RetentionPolicy::limited(m_policy.auditDays))
    {
        return 0;
    }

    if (!m_db.execute("DELETE FROM server_audit WHERE ts < ? AND id < (SELECT MAX(id) FROM server_audit) "
                      "AND id IN (SELECT id FROM server_audit ORDER BY id LIMIT ?)",
                      { cutoff(*m_policy.auditDays), kRows }))
    {
        return fail();
    }

    const std::int64_t gone = m_db.changes();
    m_counts.audit += gone;
    return gone;
}

std::int64_t Retention::changes()
{
    if (m_policy.changesDays <= 0)
    {
        return 0;
    }

    const std::int64_t changed = MachineChanges(m_db).removeOld(cutoff(m_policy.changesDays), kRows),
                       terms = changed < 0 ? 0 : AdminTermStore(m_db).removeOld(cutoff(m_policy.changesDays), kRows);

    if (changed < 0 || terms < 0)
    {
        return fail();
    }

    const std::int64_t gone = changed + terms;
    m_counts.changes += gone;
    return gone;
}

std::int64_t Retention::help()
{
    if (m_policy.helpDays <= 0)
    {
        return 0;
    }

    const std::int64_t gone = HelpStore(m_db).removeOld(cutoff(m_policy.helpDays), kRows);

    if (gone < 0)
    {
        return fail();
    }

    m_counts.help += gone;
    return gone;
}

// Markers of text whose command and install are both gone, and old markers of the rest.
std::int64_t Retention::markers()
{
    if (!m_db.execute(
            "DELETE FROM removed_data WHERE (kind, id, machine) IN (SELECT d.kind, d.id, d.machine FROM removed_data d WHERE "
            "(d.kind = 'output' AND NOT EXISTS (SELECT 1 FROM commands c WHERE c.id = d.id) "
            "AND NOT EXISTS (SELECT 1 FROM install_logs l WHERE l.log = d.id AND l.machine = d.machine) "
            "AND NOT EXISTS (SELECT 1 FROM command_results r WHERE r.command = d.id AND r.machine = d.machine AND r.parent IS NOT NULL)) "
            "OR (d.kind <> 'output' AND d.at < ?) LIMIT ?)",
            { cutoff(kMarkerDays), kRows }))
    {
        return fail();
    }

    return m_db.changes();
}

// Gives free pages back to the file system, a few at a time. Only for files made by prepareStorage(); in others SQLite
// reuses the pages and the file keeps its size.
std::int64_t Retention::freeSpace()
{
    if (m_db.engine() != updraft::db::Engine::Sqlite)
    {
        return 0;
    }

    const auto mode = m_db.queryRow("PRAGMA auto_vacuum"), before = m_db.queryRow("PRAGMA freelist_count");

    if (!mode || mode->integer(0) != 2 || !before || before->integer(0) <= kFreePages)
    {
        return 0;
    }

    if (!m_db.execute("PRAGMA incremental_vacuum(" + std::to_string(kFreePages) + ")"))
    {
        return fail();
    }

    const auto after = m_db.queryRow("PRAGMA freelist_count");
    return after ? std::max<std::int64_t>(before->integer(0) - after->integer(0), 0) : 0;
}
