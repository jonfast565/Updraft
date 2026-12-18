#include "updraft/state/StateDb.h"
#include "Migrations.h"
#include "updraft/db/QtDb.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

namespace updraft {

namespace {

// Cv: the Qt conversions plus the state's ISO-8601 timestamps.
class Cv : public QtDb {
public:
    static QDateTime time(const db::Row &r, std::size_t i) { return QDateTime::fromString(str(r, i), Qt::ISODateWithMs); }
    static std::string now() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs).toStdString(); }
};

class Rec {
public:
    static ProductRecord product(const db::Row &r)
    {
        return {Cv::str(r, 0), Cv::str(r, 1), Cv::str(r, 2), Cv::str(r, 3), Cv::str(r, 4), Cv::str(r, 5), Cv::time(r, 6)};
    }
    static DownloadRecord download(const db::Row &r)
    {
        DownloadRecord d;
        d.id = int(r.integer(0));
        d.url = Cv::str(r, 1);
        d.dest = Cv::str(r, 2);
        d.size = r.isNull(3) ? -1 : r.integer(3);
        d.received = r.integer(4);
        d.sha256 = Cv::str(r, 5);
        d.state = Cv::str(r, 6);
        d.attempts = int(r.integer(7));
        d.lastError = Cv::str(r, 8);
        return d;
    }
    static JobRecord job(const db::Row &r)
    {
        JobRecord j;
        j.id = int(r.integer(0));
        j.product = Cv::str(r, 1);
        j.kind = Cv::str(r, 2);
        j.fromVer = Cv::str(r, 3);
        j.toVer = Cv::str(r, 4);
        j.state = Cv::str(r, 5);
        j.progress = r.real(6);
        j.phase = Cv::str(r, 7);
        j.error = Cv::str(r, 8);
        j.started = Cv::time(r, 9);
        j.finished = Cv::time(r, 10);
        return j;
    }
};

constexpr const char *kProductCols = "SELECT name, install_dir, channel, installed_version, previous_version, state, updated_at FROM products";
constexpr const char *kDownloadCols = "SELECT id, url, dest, size, received, sha256, state, attempts, last_error FROM downloads";
constexpr const char *kJobCols = "SELECT id, product, kind, from_ver, to_ver, state, progress, phase, error, started, finished FROM jobs";

} // namespace

StateDb::StateDb() = default;
StateDb::~StateDb() { close(); }

int StateDb::latestSchemaVersion() { return int(migrations::all().size()); }

bool StateDb::isOpen() const { return m_db && m_db->isOpen(); }

bool StateDb::open(const QString &path, int targetVersion)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    return openUrl(QStringLiteral("sqlite://") + path, targetVersion);
}

bool StateDb::openUrl(const QString &url, int targetVersion)
{
    close();
    if (targetVersion < 0) targetVersion = latestSchemaVersion();
    std::string err;
    m_db = db::Database::open(url.toStdString(), &err);
    if (!m_db) {
        m_error = QString::fromStdString(err);
        return false;
    }
    if (!db::Migrator(migrations::all()).migrate(*m_db, targetVersion, &err)) {
        m_error = QString::fromStdString(err);
        return false;
    }
    return true;
}

void StateDb::close() { m_db.reset(); }

bool StateDb::run(std::string_view sql, const db::Params &params)
{
    if (!m_db) { m_error = QStringLiteral("database is not open"); return false; }
    if (m_db->execute(sql, params)) return true;
    m_error = QString::fromStdString(m_db->lastError());
    return false;
}

std::optional<db::Rows> StateDb::select(std::string_view sql, const db::Params &params) const
{
    if (!m_db) return std::nullopt;
    auto rows = m_db->query(sql, params);
    if (!rows) m_error = QString::fromStdString(m_db->lastError());
    return rows;
}

int StateDb::schemaVersion() const
{
    const auto rows = select("SELECT version FROM schema_version");
    return rows && !rows->empty() ? int(rows->front().integer(0)) : 0;
}

QVariant StateDb::setting(const QString &key, const QVariant &def) const
{
    const auto rows = select("SELECT value FROM settings WHERE key = ?", {Cv::text(key)});
    return rows && !rows->empty() ? QVariant(Cv::str(rows->front(), 0)) : def;
}

bool StateDb::setSetting(const QString &key, const QVariant &value)
{
    return run("INSERT INTO settings(key, value) VALUES (?, ?) ON CONFLICT(key) DO UPDATE SET value = excluded.value",
               {Cv::text(key), Cv::text(value.toString())});
}

std::optional<qint64> StateDb::currentPolicySerial() const
{
    const auto rows = select("SELECT serial FROM policy WHERE id = 1");
    if (!rows || rows->empty()) return std::nullopt;
    return rows->front().integer(0);
}

QByteArray StateDb::currentPolicyJson() const
{
    const auto rows = select("SELECT json FROM policy WHERE id = 1");
    if (!rows || rows->empty()) return {};
    const db::Blob b = rows->front().blob(0);
    return QByteArray(reinterpret_cast<const char *>(b.data()), qsizetype(b.size()));
}

StateDb::PolicyStore StateDb::storePolicy(qint64 serial, const QByteArray &json, const QString &etag)
{
    if (const auto cur = currentPolicySerial()) {
        if (serial < *cur) return PolicyStore::RejectedOlder;
        if (serial == *cur) return currentPolicyJson() == json ? PolicyStore::Unchanged : PolicyStore::RejectedConflict;
    }
    const db::Blob body(json.cbegin(), json.cend());
    const bool ok = run("INSERT INTO policy(id, serial, json, etag, fetched_at) VALUES (1, ?, ?, ?, ?) "
                        "ON CONFLICT(id) DO UPDATE SET serial = excluded.serial, json = excluded.json, "
                        "etag = excluded.etag, fetched_at = excluded.fetched_at",
                        {Cv::num(serial), body, Cv::text(etag), Cv::now()});
    return ok ? PolicyStore::Stored : PolicyStore::Error;
}

bool StateDb::upsertProduct(const ProductRecord &p)
{
    return run("INSERT INTO products(name, install_dir, channel, installed_version, previous_version, state, updated_at) "
               "VALUES (?, ?, ?, ?, ?, ?, ?) ON CONFLICT(name) DO UPDATE SET install_dir = excluded.install_dir, "
               "channel = excluded.channel, installed_version = excluded.installed_version, "
               "previous_version = excluded.previous_version, state = excluded.state, updated_at = excluded.updated_at",
               {Cv::text(p.name), Cv::text(p.installDir), Cv::text(p.channel), Cv::text(p.installedVersion),
                Cv::text(p.previousVersion), Cv::text(p.state), Cv::now()});
}

std::optional<ProductRecord> StateDb::product(const QString &name) const
{
    const auto rows = select(std::string(kProductCols) + " WHERE name = ?", {Cv::text(name)});
    if (!rows || rows->empty()) return std::nullopt;
    return Rec::product(rows->front());
}

QList<ProductRecord> StateDb::products() const
{
    QList<ProductRecord> out;
    if (const auto rows = select(std::string(kProductCols) + " ORDER BY name"))
        for (const db::Row &r : *rows) out.append(Rec::product(r));
    return out;
}

bool StateDb::addEvent(const QString &level, const QString &product, const QString &message)
{
    return run("INSERT INTO events(ts, level, product, message) VALUES (?, ?, ?, ?)",
               {Cv::now(), Cv::text(level), Cv::textOrNull(product), Cv::text(message)});
}

bool StateDb::queueReport(const std::string &json, int cap)
{
    if (!run("INSERT INTO report_outbox(ts, body) VALUES (?, ?)", {Cv::now(), json})) return false;
    return run("DELETE FROM report_outbox WHERE id NOT IN (SELECT id FROM report_outbox ORDER BY id DESC LIMIT ?)",
               {Cv::num(std::max(1, cap))});
}

std::vector<std::pair<std::int64_t, std::string>> StateDb::pendingReports(int limit) const
{
    std::vector<std::pair<std::int64_t, std::string>> out;
    if (const auto rows = select("SELECT id, body FROM report_outbox ORDER BY id ASC LIMIT ?", {Cv::num(limit)}))
        for (const db::Row &r : *rows) out.emplace_back(r.integer(0), r.text(1));
    return out;
}

bool StateDb::dropReports(const std::vector<std::int64_t> &ids)
{
    for (const std::int64_t id : ids)
        if (!run("DELETE FROM report_outbox WHERE id = ?", {Cv::num(id)})) return false;
    return true;
}

int StateDb::pendingReportCount() const
{
    const auto rows = select("SELECT COUNT(*) FROM report_outbox");
    return rows && !rows->empty() ? int(rows->front().integer(0)) : 0;
}

QList<EventRecord> StateDb::recentEvents(int limit) const
{
    QList<EventRecord> out;
    if (const auto rows = select("SELECT ts, level, product, message FROM events ORDER BY id DESC LIMIT ?", {Cv::num(limit)}))
        for (const db::Row &r : *rows) out.append({Cv::time(r, 0), Cv::str(r, 1), Cv::str(r, 2), Cv::str(r, 3)});
    return out;
}

int StateDb::createDownload(const QString &url, const QString &dest, qint64 size, const QString &sha256)
{
    if (!m_db) return 0;
    const auto id = m_db->insert("INSERT INTO downloads(url, dest, size, sha256, state) VALUES (?, ?, ?, ?, 'queued')",
                                 {Cv::text(url), Cv::text(dest), Cv::num(size), Cv::text(sha256)});
    if (!id) m_error = QString::fromStdString(m_db->lastError());
    return id ? int(*id) : 0;
}

bool StateDb::updateDownload(int id, qint64 received, const QString &state, int attempts, const QString &lastError)
{
    return run("UPDATE downloads SET received = ?, state = ?, attempts = ?, last_error = ? WHERE id = ?",
               {Cv::num(received), Cv::text(state), Cv::num(attempts), Cv::textOrNull(lastError), Cv::num(id)})
           && m_db->changes() == 1;
}

std::optional<DownloadRecord> StateDb::download(int id) const
{
    const auto rows = select(std::string(kDownloadCols) + " WHERE id = ?", {Cv::num(id)});
    if (!rows || rows->empty()) return std::nullopt;
    return Rec::download(rows->front());
}

QList<DownloadRecord> StateDb::unfinishedDownloads() const
{
    QList<DownloadRecord> out;
    if (const auto rows = select(std::string(kDownloadCols) + " WHERE state NOT IN ('done') ORDER BY id"))
        for (const db::Row &r : *rows) out.append(Rec::download(r));
    return out;
}

int StateDb::createJob(const QString &product, const QString &kind, const QString &fromVer, const QString &toVer)
{
    if (!m_db) return 0;
    const auto id = m_db->insert("INSERT INTO jobs(product, kind, from_ver, to_ver, state, started) VALUES (?, ?, ?, ?, 'running', ?)",
                                 {Cv::text(product), Cv::text(kind), Cv::text(fromVer), Cv::text(toVer), Cv::now()});
    if (!id) m_error = QString::fromStdString(m_db->lastError());
    return id ? int(*id) : 0;
}

bool StateDb::updateJob(int id, const QString &state, const QString &phase, double progress, const QString &error)
{
    const bool terminal = state != u"running";
    db::Params p{Cv::text(state), Cv::text(phase), progress, Cv::textOrNull(error)};
    // finished is only set when the job reaches a terminal state
    const std::string sql = terminal ? "UPDATE jobs SET state = ?, phase = ?, progress = ?, error = ?, finished = ? WHERE id = ?"
                                     : "UPDATE jobs SET state = ?, phase = ?, progress = ?, error = ? WHERE id = ?";
    if (terminal) p.push_back(Cv::now());
    p.push_back(Cv::num(id));
    return run(sql, p) && m_db->changes() == 1;
}

QList<JobRecord> StateDb::jobsInState(const QString &state) const
{
    QList<JobRecord> out;
    if (const auto rows = select(std::string(kJobCols) + " WHERE state = ? ORDER BY id", {Cv::text(state)}))
        for (const db::Row &r : *rows) out.append(Rec::job(r));
    return out;
}

std::optional<JobRecord> StateDb::job(int id) const
{
    const auto rows = select(std::string(kJobCols) + " WHERE id = ?", {Cv::num(id)});
    if (!rows || rows->empty()) return std::nullopt;
    return Rec::job(rows->front());
}

QList<JobRecord> StateDb::recentJobs(int limit) const
{
    QList<JobRecord> out;
    if (const auto rows = select(std::string(kJobCols) + " ORDER BY id DESC LIMIT ?", {Cv::num(std::clamp(limit, 1, 1000))}))
        for (const db::Row &r : *rows) out.append(Rec::job(r));
    return out;
}

double StateDb::typicalJobSeconds(const QString &product) const
{
    QList<double> s;
    if (const auto rows = select(std::string(kJobCols) + " WHERE product = ? AND state = 'succeeded' ORDER BY id DESC LIMIT 5", {Cv::text(product)}))
        for (const db::Row &r : *rows)
            if (const double d = Rec::job(r).seconds(); d >= 0) s << d;
    if (s.isEmpty()) return -1;
    std::sort(s.begin(), s.end());
    return s[s.size() / 2];
}

QDateTime StateDb::lastInstalled(const QString &product, const QString &version) const
{
    const auto rows = select(std::string(kJobCols) + " WHERE product = ? AND to_ver = ? AND state = 'succeeded' AND kind <> 'uninstall' ORDER BY id DESC LIMIT 1",
                             {Cv::text(product), Cv::text(version)});
    return rows && !rows->empty() ? Rec::job(rows->front()).finished : QDateTime();
}

bool StateDb::appendJournal(int jobId, int seq, const QString &op, const QString &argsJson, const QString &undoJson, const QString &status)
{
    return run("INSERT INTO journal(job_id, seq, op, args_json, undo_json, status) VALUES (?, ?, ?, ?, ?, ?)",
               {Cv::num(jobId), Cv::num(seq), Cv::text(op), Cv::text(argsJson), Cv::text(undoJson), Cv::text(status)});
}

bool StateDb::setJournalStatus(int jobId, int seq, const QString &status)
{
    return run("UPDATE journal SET status = ? WHERE job_id = ? AND seq = ?", {Cv::text(status), Cv::num(jobId), Cv::num(seq)})
           && m_db->changes() == 1;
}

QList<JournalEntry> StateDb::journal(int jobId) const
{
    QList<JournalEntry> out;
    if (const auto rows = select("SELECT job_id, seq, op, args_json, undo_json, status FROM journal WHERE job_id = ? ORDER BY seq", {Cv::num(jobId)}))
        for (const db::Row &r : *rows) out.append({int(r.integer(0)), int(r.integer(1)), Cv::str(r, 2), Cv::str(r, 3), Cv::str(r, 4), Cv::str(r, 5)});
    return out;
}

bool StateDb::clearJournal(int jobId) { return run("DELETE FROM journal WHERE job_id = ?", {Cv::num(jobId)}); }

bool StateDb::replaceInstallLog(const QString &product, const QString &version, const QList<InstallLogEntry> &entries)
{
    if (!m_db) return false;
    db::Transaction tx(*m_db);
    if (!tx.started()) { m_error = QString::fromStdString(m_db->lastError()); return false; }
    if (!run("DELETE FROM install_log WHERE product = ? AND version = ?", {Cv::text(product), Cv::text(version)})) return false;
    for (const InstallLogEntry &e : entries)
        if (!run("INSERT INTO install_log(product, version, kind, target, meta) VALUES (?, ?, ?, ?, ?)",
                 {Cv::text(product), Cv::text(version), Cv::text(e.kind), Cv::text(e.target), Cv::text(e.meta)}))
            return false;
    if (tx.commit()) return true;
    m_error = QString::fromStdString(m_db->lastError());
    return false;
}

QList<InstallLogEntry> StateDb::installLog(const QString &product, const QString &version) const
{
    QList<InstallLogEntry> out;
    if (const auto rows = select("SELECT kind, target, meta FROM install_log WHERE product = ? AND version = ? ORDER BY id",
                                 {Cv::text(product), Cv::text(version)}))
        for (const db::Row &r : *rows) out.append({Cv::str(r, 0), Cv::str(r, 1), Cv::str(r, 2)});
    return out;
}

bool StateDb::clearInstallLog(const QString &product, const QString &version) { return replaceInstallLog(product, version, {}); }

} // namespace updraft
