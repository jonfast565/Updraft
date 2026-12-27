#include "updraft/state/StateDb.h"
#include "Migrations.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <charconv>

#include <algorithm>

namespace updraft
{

namespace
{

db::Value orNull(const std::string& v)
{
    return v.empty() ? db::Value{} : db::Value(v);
}

db::Value num(std::int64_t n)
{
    return n;
}

// Timestamps are stored as ISO-8601 UTC text with milliseconds ("2026-12-19T04:43:00.123Z").
std::string now()
{
    return base::Time::toIso(base::Time::now(), true);
}

std::optional<base::TimePoint> time(const db::Row& r, std::size_t i)
{
    return base::Time::parseIso(r.text(i));
}

class Rec
{
public:
    static ProductRecord product(const db::Row& r)
    {
        return { r.text(0), r.text(1), r.text(2), r.text(3), r.text(4), r.text(5), time(r, 6) };
    }

    static DownloadRecord download(const db::Row& r)
    {
        DownloadRecord d;
        d.id = int(r.integer(0));
        d.url = r.text(1);
        d.dest = r.text(2);
        d.size = r.isNull(3) ? -1 : r.integer(3);
        d.received = r.integer(4);
        d.sha256 = r.text(5);
        d.state = r.text(6);
        d.attempts = int(r.integer(7));
        d.lastError = r.text(8);
        return d;
    }

    static JobRecord job(const db::Row& r)
    {
        JobRecord j;
        j.id = int(r.integer(0));
        j.product = r.text(1);
        j.kind = r.text(2);
        j.fromVer = r.text(3);
        j.toVer = r.text(4);
        j.state = r.text(5);
        j.progress = r.real(6);
        j.phase = r.text(7);
        j.error = r.text(8);
        j.started = time(r, 9);
        j.finished = time(r, 10);
        return j;
    }
};

constexpr const char* kProductCols =
    "SELECT name, install_dir, channel, installed_version, previous_version, state, updated_at FROM products";
constexpr const char* kDownloadCols =
    "SELECT id, url, dest, size, received, sha256, state, attempts, last_error FROM downloads";
constexpr const char* kJobCols =
    "SELECT id, product, kind, from_ver, to_ver, state, progress, phase, error, started, finished FROM jobs";

} // namespace

StateDb::StateDb() = default;

StateDb::~StateDb()
{
    close();
}

int StateDb::latestSchemaVersion()
{
    return int(migrations::all().size());
}

bool StateDb::isOpen() const
{
    return m_db && m_db->isOpen();
}

bool StateDb::open(const std::string& path, int targetVersion)
{
    const std::size_t slash = path.find_last_of("/\\");
    if (slash != std::string::npos && slash > 0)
    {
        base::Fs::makeDirs(path.substr(0, slash));
    }

    return openUrl("sqlite://" + path, targetVersion);
}

bool StateDb::openUrl(const std::string& url, int targetVersion)
{
    close();

    if (targetVersion < 0)
    {
        targetVersion = latestSchemaVersion();
    }

    std::string err;
    m_db = db::Database::open(url, &err);

    if (!m_db)
    {
        m_error = err;
        return false;
    }

    if (!db::Migrator(migrations::all()).migrate(*m_db, targetVersion, &err))
    {
        m_error = err;
        return false;
    }

    return true;
}

void StateDb::close()
{
    m_db.reset();
}

bool StateDb::run(std::string_view sql, const db::Params& params)
{
    if (!m_db)
    {
        m_error = "database is not open";
        return false;
    }

    if (m_db->execute(sql, params))
    {
        return true;
    }

    m_error = m_db->lastError();
    return false;
}

std::optional<db::Rows> StateDb::select(std::string_view sql, const db::Params& params) const
{
    if (!m_db)
    {
        return std::nullopt;
    }

    auto rows = m_db->query(sql, params);

    if (!rows)
    {
        m_error = m_db->lastError();
    }

    return rows;
}

int StateDb::schemaVersion() const
{
    const auto rows = select("SELECT version FROM schema_version");
    return rows && !rows->empty() ? int(rows->front().integer(0)) : 0;
}

std::string StateDb::setting(const std::string& key) const
{
    const auto rows = select("SELECT value FROM settings WHERE key = ?", { key });
    return rows && !rows->empty() ? rows->front().text(0) : std::string();
}

std::optional<std::string> StateDb::readSetting(const std::string& key) const
{
    const auto rows = select("SELECT value FROM settings WHERE key = ?", { key });

    if (!rows)
    {
        return std::nullopt;
    }

    return rows->empty() ? std::string() : rows->front().text(0);
}

bool StateDb::setSetting(const std::string& key, const std::string& value)
{
    return run("INSERT INTO settings(key, value) VALUES (?, ?) ON CONFLICT(key) DO UPDATE SET value = excluded.value",
               { key, value });
}

std::int64_t StateDb::settingNumber(const std::string& key) const
{
    std::int64_t v = 0;
    return base::Text::toInt64(setting(key), &v) ? v : 0;
}

std::optional<std::int64_t> StateDb::currentPolicySerial() const
{
    const auto rows = select("SELECT serial FROM policy WHERE id = 1");

    if (!rows || rows->empty())
    {
        return std::nullopt;
    }

    return rows->front().integer(0);
}

std::string StateDb::currentPolicyJson() const
{
    const auto rows = select("SELECT json FROM policy WHERE id = 1");

    if (!rows || rows->empty())
    {
        return {};
    }

    const db::Blob b = rows->front().blob(0);
    return std::string(reinterpret_cast<const char*>(b.data()), b.size());
}

bool StateDb::storePolicy(std::int64_t serial, const std::string& json, const std::string& etag)
{
    const db::Blob body(json.begin(), json.end());
    return run("INSERT INTO policy(id, serial, json, etag, fetched_at) VALUES (1, ?, ?, ?, ?) "
               "ON CONFLICT(id) DO UPDATE SET serial = excluded.serial, json = excluded.json, "
               "etag = excluded.etag, fetched_at = excluded.fetched_at",
               { num(serial), body, etag, now() });
}

bool StateDb::upsertProduct(const ProductRecord& p)
{
    return run(
        "INSERT INTO products(name, install_dir, channel, installed_version, previous_version, state, updated_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?) ON CONFLICT(name) DO UPDATE SET install_dir = excluded.install_dir, "
        "channel = excluded.channel, installed_version = excluded.installed_version, "
        "previous_version = excluded.previous_version, state = excluded.state, updated_at = excluded.updated_at",
        { p.name, p.installDir, p.channel, p.installedVersion, p.previousVersion, p.state, now() });
}

std::optional<ProductRecord> StateDb::product(const std::string& name) const
{
    const auto rows = select(std::string(kProductCols) + " WHERE name = ?", { name });

    if (!rows || rows->empty())
    {
        return std::nullopt;
    }

    return Rec::product(rows->front());
}

std::vector<ProductRecord> StateDb::products() const
{
    std::vector<ProductRecord> out;

    if (const auto rows = select(std::string(kProductCols) + " ORDER BY name"))
    {
        for (const db::Row& r : *rows)
        {
            out.push_back(Rec::product(r));
        }
    }

    return out;
}

bool StateDb::addEvent(const std::string& level, const std::string& product, const std::string& message)
{
    return run("INSERT INTO events(ts, level, product, message) VALUES (?, ?, ?, ?)",
               { now(), level, orNull(product), message }) &&
           run("DELETE FROM events WHERE id <= (SELECT MAX(id) FROM events) - ?", { num(kMaxEvents) });
}

bool StateDb::queueReport(const std::string& json, int cap)
{
    if (!run("INSERT INTO report_outbox(ts, body) VALUES (?, ?)", { now(), json }))
    {
        return false;
    }

    return run("DELETE FROM report_outbox WHERE id NOT IN (SELECT id FROM report_outbox ORDER BY id DESC LIMIT ?)",
               { num(std::max(1, cap)) });
}

std::vector<std::pair<std::int64_t, std::string>> StateDb::pendingReports(int limit) const
{
    std::vector<std::pair<std::int64_t, std::string>> out;

    if (const auto rows = select("SELECT id, body FROM report_outbox ORDER BY id ASC LIMIT ?", { num(limit) }))
    {
        for (const db::Row& r : *rows)
        {
            out.emplace_back(r.integer(0), r.text(1));
        }
    }

    return out;
}

bool StateDb::dropReports(const std::vector<std::int64_t>& ids)
{
    for (const std::int64_t id : ids)
    {
        if (!run("DELETE FROM report_outbox WHERE id = ?", { num(id) }))
        {
            return false;
        }
    }

    return true;
}

int StateDb::pendingReportCount() const
{
    const auto rows = select("SELECT COUNT(*) FROM report_outbox");
    return rows && !rows->empty() ? int(rows->front().integer(0)) : 0;
}

std::vector<EventRecord> StateDb::recentEvents(int limit) const
{
    std::vector<EventRecord> out;

    if (const auto rows =
            select("SELECT ts, level, product, message FROM events ORDER BY id DESC LIMIT ?", { num(limit) }))
    {
        for (const db::Row& r : *rows)
        {
            out.push_back({ time(r, 0), r.text(1), r.text(2), r.text(3) });
        }
    }

    return out;
}

int StateDb::createDownload(const std::string& url, const std::string& dest, std::int64_t size,
                            const std::string& sha256)
{
    if (!m_db)
    {
        return 0;
    }

    const auto id = m_db->insert("INSERT INTO downloads(url, dest, size, sha256, state) VALUES (?, ?, ?, ?, 'queued')",
                                 { url, dest, size, sha256 });

    if (!id)
    {
        m_error = m_db->lastError();
    }

    return id ? int(*id) : 0;
}

bool StateDb::updateDownload(int id, std::int64_t received, const std::string& state, int attempts,
                             const std::string& lastError)
{
    return run("UPDATE downloads SET received = ?, state = ?, attempts = ?, last_error = ? WHERE id = ?",
               { received, state, num(attempts), lastError.empty() ? db::Value{} : db::Value(lastError), num(id) }) &&
           m_db->changes() == 1;
}

std::optional<DownloadRecord> StateDb::download(int id) const
{
    const auto rows = select(std::string(kDownloadCols) + " WHERE id = ?", { num(id) });

    if (!rows || rows->empty())
    {
        return std::nullopt;
    }

    return Rec::download(rows->front());
}

std::vector<DownloadRecord> StateDb::unfinishedDownloads() const
{
    std::vector<DownloadRecord> out;

    if (const auto rows = select(std::string(kDownloadCols) + " WHERE state NOT IN ('done') ORDER BY id"))
    {
        for (const db::Row& r : *rows)
        {
            out.push_back(Rec::download(r));
        }
    }

    return out;
}

int StateDb::createJob(const std::string& product, const std::string& kind, const std::string& fromVer,
                       const std::string& toVer)
{
    if (!m_db)
    {
        return 0;
    }

    const auto id = m_db->insert(
        "INSERT INTO jobs(product, kind, from_ver, to_ver, state, started) VALUES (?, ?, ?, ?, 'running', ?)",
        { product, kind, fromVer, toVer, now() });

    if (!id)
    {
        m_error = m_db->lastError();
    }

    return id ? int(*id) : 0;
}

bool StateDb::updateJob(int id, const std::string& state, const std::string& phase, double progress,
                        const std::string& error)
{
    const bool terminal = state != "running";
    db::Params p{ state, phase, progress, orNull(error) };
    // finished is only set when the job reaches a terminal state
    const std::string sql =
        terminal ? "UPDATE jobs SET state = ?, phase = ?, progress = ?, error = ?, finished = ? WHERE id = ?"
                 : "UPDATE jobs SET state = ?, phase = ?, progress = ?, error = ? WHERE id = ?";

    if (terminal)
    {
        p.push_back(now());
    }

    p.push_back(num(id));
    return run(sql, p) && m_db->changes() == 1;
}

std::vector<JobRecord> StateDb::jobsInState(const std::string& state) const
{
    std::vector<JobRecord> out;

    if (const auto rows = select(std::string(kJobCols) + " WHERE state = ? ORDER BY id", { state }))
    {
        for (const db::Row& r : *rows)
        {
            out.push_back(Rec::job(r));
        }
    }

    return out;
}

std::optional<JobRecord> StateDb::job(int id) const
{
    const auto rows = select(std::string(kJobCols) + " WHERE id = ?", { num(id) });

    if (!rows || rows->empty())
    {
        return std::nullopt;
    }

    return Rec::job(rows->front());
}

std::vector<JobRecord> StateDb::recentJobs(int limit) const
{
    std::vector<JobRecord> out;

    if (const auto rows =
            select(std::string(kJobCols) + " ORDER BY id DESC LIMIT ?", { num(std::clamp(limit, 1, 1000)) }))
    {
        for (const db::Row& r : *rows)
        {
            out.push_back(Rec::job(r));
        }
    }

    return out;
}

double StateDb::typicalJobSeconds(const std::string& product) const
{
    std::vector<double> s;

    if (const auto rows =
            select(std::string(kJobCols) +
                       " WHERE product = ? AND state = 'succeeded' AND kind <> 'uninstall' ORDER BY id DESC LIMIT 5",
                   { product }))
    {
        for (const db::Row& r : *rows)
        {
            if (const double d = Rec::job(r).seconds(); d >= 0)
            {
                s.push_back(d);
            }
        }
    }

    if (s.empty())
    {
        return -1;
    }

    std::sort(s.begin(), s.end());
    return s[s.size() / 2];
}

std::optional<base::TimePoint> StateDb::lastInstalled(const std::string& product, const std::string& version) const
{
    const auto rows = select(
        std::string(kJobCols) +
            " WHERE product = ? AND to_ver = ? AND state = 'succeeded' AND kind <> 'uninstall' ORDER BY id DESC LIMIT 1",
        { product, version });
    return rows && !rows->empty() ? Rec::job(rows->front()).finished : std::nullopt;
}

bool StateDb::appendJournal(int jobId, int seq, const std::string& op, const std::string& argsJson,
                            const std::string& undoJson, const std::string& status)
{
    return run("INSERT INTO journal(job_id, seq, op, args_json, undo_json, status) VALUES (?, ?, ?, ?, ?, ?)",
               { num(jobId), num(seq), op, argsJson, undoJson, status });
}

bool StateDb::setJournalStatus(int jobId, int seq, const std::string& status)
{
    return run("UPDATE journal SET status = ? WHERE job_id = ? AND seq = ?", { status, num(jobId), num(seq) }) &&
           m_db->changes() == 1;
}

std::vector<JournalRow> StateDb::journal(int jobId) const
{
    std::vector<JournalRow> out;

    if (const auto rows =
            select("SELECT job_id, seq, op, args_json, undo_json, status FROM journal WHERE job_id = ? ORDER BY seq",
                   { num(jobId) }))
    {
        for (const db::Row& r : *rows)
        {
            out.push_back({ int(r.integer(0)), int(r.integer(1)), r.text(2), r.text(3), r.text(4), r.text(5) });
        }
    }

    return out;
}

bool StateDb::clearJournal(int jobId)
{
    return run("DELETE FROM journal WHERE job_id = ?", { num(jobId) });
}

bool StateDb::replaceInstallLog(const std::string& product, const std::string& version,
                                const std::vector<InstallLogRow>& entries)
{
    if (!m_db)
    {
        return false;
    }

    db::Transaction tx(*m_db);

    if (!tx.started())
    {
        m_error = m_db->lastError();
        return false;
    }

    if (!run("DELETE FROM install_log WHERE product = ? AND version = ?", { product, version }))
    {
        return false;
    }

    for (const InstallLogRow& e : entries)
    {
        if (!run("INSERT INTO install_log(product, version, kind, target, meta) VALUES (?, ?, ?, ?, ?)",
                 { product, version, e.kind, e.target, e.meta }))
        {
            return false;
        }
    }

    if (tx.commit())
    {
        return true;
    }

    m_error = m_db->lastError();
    return false;
}

std::vector<InstallLogRow> StateDb::installLog(const std::string& product, const std::string& version) const
{
    std::vector<InstallLogRow> out;

    if (const auto rows =
            select("SELECT kind, target, meta FROM install_log WHERE product = ? AND version = ? ORDER BY id",
                   { product, version }))
    {
        for (const db::Row& r : *rows)
        {
            out.push_back({ r.text(0), r.text(1), r.text(2) });
        }
    }

    return out;
}

bool StateDb::clearInstallLog(const std::string& product, const std::string& version)
{
    return replaceInstallLog(product, version, {});
}

bool StateDb::removeProduct(int jobId, const std::string& product, const std::vector<std::string>& settings)
{
    if (!m_db)
    {
        return false;
    }

    db::Transaction tx(*m_db);

    if (!tx.started())
    {
        m_error = m_db->lastError();
        return false;
    }

    if (!updateJob(jobId, "succeeded", "done", 1) || !clearJournal(jobId))
    {
        return false;
    }

    if (!run("DELETE FROM products WHERE name = ?", { product }) ||
        !run("DELETE FROM install_log WHERE product = ?", { product }))
    {
        return false;
    }

    for (const std::string& name : settings)
    {
        if (!run("DELETE FROM settings WHERE key = ?", { name + "." + product }))
        {
            return false;
        }
    }

    if (tx.commit())
    {
        return true;
    }

    m_error = m_db->lastError();
    return false;
}

} // namespace updraft
