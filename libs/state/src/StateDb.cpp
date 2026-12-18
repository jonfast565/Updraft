#include "updraft/state/StateDb.h"
#include "Migrations.h"

#include <QAtomicInt>
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>

namespace updraft {

namespace {
QAtomicInt g_connectionCounter;
QString now() { return QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs); }
} // namespace

StateDb::StateDb()
    : m_connection(QStringLiteral("updraft-state-%1").arg(g_connectionCounter.fetchAndAddRelaxed(1)))
{
}

StateDb::~StateDb() { close(); }

int StateDb::latestSchemaVersion() { return int(migrations::all().size()); }

QSqlDatabase StateDb::database() const
{
    return QSqlDatabase::database(m_connection, false);
}

bool StateDb::isOpen() const
{
    return QSqlDatabase::contains(m_connection) && database().isOpen();
}

bool StateDb::open(const QString &path, int targetVersion)
{
    close();
    if (targetVersion < 0)
        targetVersion = latestSchemaVersion();

    QDir().mkpath(QFileInfo(path).absolutePath());
    QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), m_connection);
    if (!db.isValid()) {
        m_error = QStringLiteral("QSQLITE driver not available");
        return false;
    }
    db.setDatabaseName(path);
    db.setConnectOptions(QStringLiteral("QSQLITE_BUSY_TIMEOUT=5000"));
    if (!db.open()) {
        m_error = db.lastError().text();
        return false;
    }
    if (!exec(QStringLiteral("PRAGMA journal_mode=WAL")) || !exec(QStringLiteral("PRAGMA foreign_keys=ON"))
        || !exec(QStringLiteral("PRAGMA synchronous=NORMAL")))
        return false;
    if (!exec(QStringLiteral("CREATE TABLE IF NOT EXISTS schema_version (version INTEGER NOT NULL)")))
        return false;
    return migrate(targetVersion);
}

void StateDb::close()
{
    if (!QSqlDatabase::contains(m_connection))
        return;
    {
        QSqlDatabase db = QSqlDatabase::database(m_connection, false);
        if (db.isOpen())
            db.close();
    }
    QSqlDatabase::removeDatabase(m_connection);
}

bool StateDb::exec(const QString &sql)
{
    QSqlQuery q(database());
    if (!q.exec(sql)) {
        m_error = q.lastError().text() + QStringLiteral(" [") + sql.left(80) + u']';
        return false;
    }
    return true;
}

int StateDb::schemaVersion() const
{
    QSqlQuery q(database());
    if (q.exec(QStringLiteral("SELECT version FROM schema_version")) && q.next())
        return q.value(0).toInt();
    return 0;
}

bool StateDb::migrate(int targetVersion)
{
    const auto &all = migrations::all();
    int current = schemaVersion();
    if (current > latestSchemaVersion()) {
        m_error = QStringLiteral("database schema v%1 is newer than this build (v%2)").arg(current).arg(latestSchemaVersion());
        return false;
    }
    QSqlDatabase db = database();
    while (current < targetVersion) {
        if (!db.transaction()) {
            m_error = db.lastError().text();
            return false;
        }
        bool ok = true;
        for (const QString &stmt : all[size_t(current)])
            if (!(ok = exec(stmt)))
                break;
        if (ok) {
            ok = current == 0 ? exec(QStringLiteral("INSERT INTO schema_version(version) VALUES (1)"))
                              : exec(QStringLiteral("UPDATE schema_version SET version = %1").arg(current + 1));
        }
        if (!ok || !db.commit()) {
            if (ok)
                m_error = db.lastError().text();
            db.rollback();
            return false;
        }
        ++current;
    }
    return true;
}

QVariant StateDb::setting(const QString &key, const QVariant &def) const
{
    QSqlQuery q(database());
    q.prepare(QStringLiteral("SELECT value FROM settings WHERE key = ?"));
    q.addBindValue(key);
    if (q.exec() && q.next())
        return q.value(0);
    return def;
}

bool StateDb::setSetting(const QString &key, const QVariant &value)
{
    QSqlQuery q(database());
    q.prepare(QStringLiteral("INSERT INTO settings(key, value) VALUES (?, ?) "
                             "ON CONFLICT(key) DO UPDATE SET value = excluded.value"));
    q.addBindValue(key);
    q.addBindValue(value.toString());
    if (!q.exec()) {
        m_error = q.lastError().text();
        return false;
    }
    return true;
}

std::optional<qint64> StateDb::currentPolicySerial() const
{
    QSqlQuery q(database());
    if (q.exec(QStringLiteral("SELECT serial FROM policy WHERE id = 1")) && q.next())
        return q.value(0).toLongLong();
    return std::nullopt;
}

QByteArray StateDb::currentPolicyJson() const
{
    QSqlQuery q(database());
    if (q.exec(QStringLiteral("SELECT json FROM policy WHERE id = 1")) && q.next())
        return q.value(0).toByteArray();
    return {};
}

StateDb::PolicyStore StateDb::storePolicy(qint64 serial, const QByteArray &json, const QString &etag)
{
    if (const auto cur = currentPolicySerial()) {
        if (serial < *cur)
            return PolicyStore::RejectedOlder;
        if (serial == *cur)
            return currentPolicyJson() == json ? PolicyStore::Unchanged : PolicyStore::RejectedConflict;
    }
    QSqlQuery q(database());
    q.prepare(QStringLiteral("INSERT INTO policy(id, serial, json, etag, fetched_at) VALUES (1, ?, ?, ?, ?) "
                             "ON CONFLICT(id) DO UPDATE SET serial = excluded.serial, json = excluded.json, "
                             "etag = excluded.etag, fetched_at = excluded.fetched_at"));
    q.addBindValue(serial);
    q.addBindValue(json);
    q.addBindValue(etag);
    q.addBindValue(now());
    if (!q.exec()) {
        m_error = q.lastError().text();
        return PolicyStore::Error;
    }
    return PolicyStore::Stored;
}

bool StateDb::upsertProduct(const ProductRecord &p)
{
    QSqlQuery q(database());
    q.prepare(QStringLiteral(
        "INSERT INTO products(name, install_dir, channel, installed_version, previous_version, state, updated_at) "
        "VALUES (?, ?, ?, ?, ?, ?, ?) ON CONFLICT(name) DO UPDATE SET install_dir = excluded.install_dir, "
        "channel = excluded.channel, installed_version = excluded.installed_version, "
        "previous_version = excluded.previous_version, state = excluded.state, updated_at = excluded.updated_at"));
    q.addBindValue(p.name);
    q.addBindValue(p.installDir);
    q.addBindValue(p.channel);
    q.addBindValue(p.installedVersion);
    q.addBindValue(p.previousVersion);
    q.addBindValue(p.state);
    q.addBindValue(now());
    if (!q.exec()) {
        m_error = q.lastError().text();
        return false;
    }
    return true;
}

namespace {
ProductRecord readProduct(const QSqlQuery &q)
{
    ProductRecord p;
    p.name = q.value(0).toString();
    p.installDir = q.value(1).toString();
    p.channel = q.value(2).toString();
    p.installedVersion = q.value(3).toString();
    p.previousVersion = q.value(4).toString();
    p.state = q.value(5).toString();
    p.updatedAt = QDateTime::fromString(q.value(6).toString(), Qt::ISODateWithMs);
    return p;
}
const char *kProductCols = "SELECT name, install_dir, channel, installed_version, previous_version, state, updated_at "
                           "FROM products";
} // namespace

std::optional<ProductRecord> StateDb::product(const QString &name) const
{
    QSqlQuery q(database());
    q.prepare(QString::fromLatin1(kProductCols) + QStringLiteral(" WHERE name = ?"));
    q.addBindValue(name);
    if (q.exec() && q.next())
        return readProduct(q);
    return std::nullopt;
}

QList<ProductRecord> StateDb::products() const
{
    QList<ProductRecord> out;
    QSqlQuery q(database());
    if (q.exec(QString::fromLatin1(kProductCols) + QStringLiteral(" ORDER BY name")))
        while (q.next())
            out.append(readProduct(q));
    return out;
}

bool StateDb::addEvent(const QString &level, const QString &product, const QString &message)
{
    QSqlQuery q(database());
    q.prepare(QStringLiteral("INSERT INTO events(ts, level, product, message) VALUES (?, ?, ?, ?)"));
    q.addBindValue(now());
    q.addBindValue(level);
    q.addBindValue(product.isEmpty() ? QVariant() : QVariant(product));
    q.addBindValue(message);
    if (!q.exec()) {
        m_error = q.lastError().text();
        return false;
    }
    return true;
}

bool StateDb::queueReport(const QByteArray &json, int cap)
{
    QSqlQuery q(database());
    q.prepare(QStringLiteral("INSERT INTO report_outbox(ts, body) VALUES (?, ?)"));
    q.addBindValue(now());
    q.addBindValue(QString::fromUtf8(json));
    if (!q.exec()) { m_error = q.lastError().text(); return false; }
    QSqlQuery trim(database());
    trim.prepare(QStringLiteral("DELETE FROM report_outbox WHERE id NOT IN (SELECT id FROM report_outbox ORDER BY id DESC LIMIT ?)"));
    trim.addBindValue(std::max(1, cap));
    if (!trim.exec()) { m_error = trim.lastError().text(); return false; }
    return true;
}

QList<QPair<qint64, QByteArray>> StateDb::pendingReports(int limit) const
{
    QList<QPair<qint64, QByteArray>> out;
    QSqlQuery q(database());
    q.prepare(QStringLiteral("SELECT id, body FROM report_outbox ORDER BY id ASC LIMIT ?"));
    q.addBindValue(limit);
    if (q.exec())
        while (q.next()) out.append({q.value(0).toLongLong(), q.value(1).toString().toUtf8()});
    return out;
}

bool StateDb::dropReports(const QList<qint64> &ids)
{
    for (const qint64 id : ids) {
        QSqlQuery q(database());
        q.prepare(QStringLiteral("DELETE FROM report_outbox WHERE id = ?"));
        q.addBindValue(id);
        if (!q.exec()) { m_error = q.lastError().text(); return false; }
    }
    return true;
}

int StateDb::pendingReportCount() const
{
    QSqlQuery q(database());
    return q.exec(QStringLiteral("SELECT COUNT(*) FROM report_outbox")) && q.next() ? q.value(0).toInt() : 0;
}

QList<EventRecord> StateDb::recentEvents(int limit) const
{
    QList<EventRecord> out;
    QSqlQuery q(database());
    q.prepare(QStringLiteral("SELECT ts, level, product, message FROM events ORDER BY id DESC LIMIT ?"));
    q.addBindValue(limit);
    if (q.exec()) {
        while (q.next())
            out.append({QDateTime::fromString(q.value(0).toString(), Qt::ISODateWithMs), q.value(1).toString(),
                        q.value(2).toString(), q.value(3).toString()});
    }
    return out;
}

int StateDb::createDownload(const QString &url, const QString &dest, qint64 size, const QString &sha256)
{
    QSqlQuery q(database());
    q.prepare(QStringLiteral("INSERT INTO downloads(url, dest, size, sha256, state) VALUES (?, ?, ?, ?, 'queued')"));
    q.addBindValue(url);
    q.addBindValue(dest);
    q.addBindValue(size);
    q.addBindValue(sha256);
    if (!q.exec()) {
        m_error = q.lastError().text();
        return 0;
    }
    return q.lastInsertId().toInt();
}

bool StateDb::updateDownload(int id, qint64 received, const QString &state, int attempts, const QString &lastError)
{
    QSqlQuery q(database());
    q.prepare(QStringLiteral("UPDATE downloads SET received = ?, state = ?, attempts = ?, last_error = ? WHERE id = ?"));
    q.addBindValue(received);
    q.addBindValue(state);
    q.addBindValue(attempts);
    q.addBindValue(lastError.isEmpty() ? QVariant() : QVariant(lastError));
    q.addBindValue(id);
    if (!q.exec()) {
        m_error = q.lastError().text();
        return false;
    }
    return q.numRowsAffected() == 1;
}

namespace {
DownloadRecord readDownload(const QSqlQuery &q)
{
    DownloadRecord d;
    d.id = q.value(0).toInt();
    d.url = q.value(1).toString();
    d.dest = q.value(2).toString();
    d.size = q.value(3).isNull() ? -1 : q.value(3).toLongLong();
    d.received = q.value(4).toLongLong();
    d.sha256 = q.value(5).toString();
    d.state = q.value(6).toString();
    d.attempts = q.value(7).toInt();
    d.lastError = q.value(8).toString();
    return d;
}
const char *kDownloadCols = "SELECT id, url, dest, size, received, sha256, state, attempts, last_error FROM downloads";
} // namespace

std::optional<DownloadRecord> StateDb::download(int id) const
{
    QSqlQuery q(database());
    q.prepare(QString::fromLatin1(kDownloadCols) + QStringLiteral(" WHERE id = ?"));
    q.addBindValue(id);
    if (q.exec() && q.next())
        return readDownload(q);
    return std::nullopt;
}

QList<DownloadRecord> StateDb::unfinishedDownloads() const
{
    QList<DownloadRecord> out;
    QSqlQuery q(database());
    if (q.exec(QString::fromLatin1(kDownloadCols) + QStringLiteral(" WHERE state NOT IN ('done') ORDER BY id")))
        while (q.next())
            out.append(readDownload(q));
    return out;
}

int StateDb::createJob(const QString &product, const QString &kind, const QString &fromVer, const QString &toVer)
{
    QSqlQuery q(database());
    q.prepare(QStringLiteral("INSERT INTO jobs(product, kind, from_ver, to_ver, state, started) "
                             "VALUES (?, ?, ?, ?, 'running', ?)"));
    q.addBindValue(product);
    q.addBindValue(kind);
    q.addBindValue(fromVer);
    q.addBindValue(toVer);
    q.addBindValue(now());
    if (!q.exec()) {
        m_error = q.lastError().text();
        return 0;
    }
    return q.lastInsertId().toInt();
}

bool StateDb::updateJob(int id, const QString &state, const QString &phase, double progress, const QString &error)
{
    const bool terminal = state != u"running";
    QSqlQuery q(database());
    q.prepare(QStringLiteral("UPDATE jobs SET state = ?, phase = ?, progress = ?, error = ?, "
                             "finished = CASE WHEN ? THEN ? ELSE finished END WHERE id = ?"));
    q.addBindValue(state);
    q.addBindValue(phase);
    q.addBindValue(progress);
    q.addBindValue(error.isEmpty() ? QVariant() : QVariant(error));
    q.addBindValue(terminal ? 1 : 0);
    q.addBindValue(now());
    q.addBindValue(id);
    if (!q.exec()) {
        m_error = q.lastError().text();
        return false;
    }
    return q.numRowsAffected() == 1;
}

namespace {
JobRecord readJob(const QSqlQuery &q)
{
    JobRecord j;
    j.id = q.value(0).toInt();
    j.product = q.value(1).toString();
    j.kind = q.value(2).toString();
    j.fromVer = q.value(3).toString();
    j.toVer = q.value(4).toString();
    j.state = q.value(5).toString();
    j.progress = q.value(6).toDouble();
    j.phase = q.value(7).toString();
    j.error = q.value(8).toString();
    j.started = QDateTime::fromString(q.value(9).toString(), Qt::ISODateWithMs);
    j.finished = QDateTime::fromString(q.value(10).toString(), Qt::ISODateWithMs);
    return j;
}
const char *kJobCols = "SELECT id, product, kind, from_ver, to_ver, state, progress, phase, error, started, finished FROM jobs";
} // namespace

std::optional<JobRecord> StateDb::job(int id) const
{
    QSqlQuery q(database());
    q.prepare(QString::fromLatin1(kJobCols) + QStringLiteral(" WHERE id = ?"));
    q.addBindValue(id);
    if (q.exec() && q.next())
        return readJob(q);
    return std::nullopt;
}

QList<JobRecord> StateDb::jobsInState(const QString &state) const
{
    QList<JobRecord> out;
    QSqlQuery q(database());
    q.prepare(QString::fromLatin1(kJobCols) + QStringLiteral(" WHERE state = ? ORDER BY id"));
    q.addBindValue(state);
    if (q.exec())
        while (q.next())
            out.append(readJob(q));
    return out;
}

QList<JobRecord> StateDb::recentJobs(int limit) const
{
    QList<JobRecord> out;
    QSqlQuery q(database());
    q.prepare(QString::fromLatin1(kJobCols) + QStringLiteral(" ORDER BY id DESC LIMIT ?"));
    q.addBindValue(std::clamp(limit, 1, 1000));
    if (q.exec())
        while (q.next())
            out.append(readJob(q));
    return out;
}

double StateDb::typicalJobSeconds(const QString &product) const
{
    QList<double> s;
    QSqlQuery q(database());
    q.prepare(QString::fromLatin1(kJobCols) + QStringLiteral(" WHERE product = ? AND state = 'succeeded' ORDER BY id DESC LIMIT 5"));
    q.addBindValue(product);
    if (q.exec())
        while (q.next())
            if (const double d = readJob(q).seconds(); d >= 0) s << d;
    if (s.isEmpty()) return -1;
    std::sort(s.begin(), s.end());
    return s[s.size() / 2];
}

QDateTime StateDb::lastInstalled(const QString &product, const QString &version) const
{
    QSqlQuery q(database());
    q.prepare(QString::fromLatin1(kJobCols) + QStringLiteral(" WHERE product = ? AND to_ver = ? AND state = 'succeeded' AND kind <> 'uninstall' ORDER BY id DESC LIMIT 1"));
    q.addBindValue(product);
    q.addBindValue(version);
    if (q.exec() && q.next()) return readJob(q).finished;
    return {};
}

bool StateDb::appendJournal(int jobId, int seq, const QString &op, const QString &argsJson, const QString &undoJson,
                            const QString &status)
{
    QSqlQuery q(database());
    q.prepare(QStringLiteral("INSERT INTO journal(job_id, seq, op, args_json, undo_json, status) VALUES (?, ?, ?, ?, ?, ?)"));
    q.addBindValue(jobId);
    q.addBindValue(seq);
    q.addBindValue(op);
    q.addBindValue(argsJson);
    q.addBindValue(undoJson);
    q.addBindValue(status);
    if (!q.exec()) {
        m_error = q.lastError().text();
        return false;
    }
    return true;
}

bool StateDb::setJournalStatus(int jobId, int seq, const QString &status)
{
    QSqlQuery q(database());
    q.prepare(QStringLiteral("UPDATE journal SET status = ? WHERE job_id = ? AND seq = ?"));
    q.addBindValue(status);
    q.addBindValue(jobId);
    q.addBindValue(seq);
    if (!q.exec()) {
        m_error = q.lastError().text();
        return false;
    }
    return q.numRowsAffected() == 1;
}

QList<JournalEntry> StateDb::journal(int jobId) const
{
    QList<JournalEntry> out;
    QSqlQuery q(database());
    q.prepare(QStringLiteral("SELECT job_id, seq, op, args_json, undo_json, status FROM journal WHERE job_id = ? ORDER BY seq"));
    q.addBindValue(jobId);
    if (q.exec())
        while (q.next())
            out.append({q.value(0).toInt(), q.value(1).toInt(), q.value(2).toString(), q.value(3).toString(),
                        q.value(4).toString(), q.value(5).toString()});
    return out;
}

bool StateDb::clearJournal(int jobId)
{
    QSqlQuery q(database());
    q.prepare(QStringLiteral("DELETE FROM journal WHERE job_id = ?"));
    q.addBindValue(jobId);
    if (!q.exec()) {
        m_error = q.lastError().text();
        return false;
    }
    return true;
}

bool StateDb::replaceInstallLog(const QString &product, const QString &version, const QList<InstallLogEntry> &entries)
{
    QSqlDatabase db = database();
    if (!db.transaction()) {
        m_error = db.lastError().text();
        return false;
    }
    QSqlQuery del(db);
    del.prepare(QStringLiteral("DELETE FROM install_log WHERE product = ? AND version = ?"));
    del.addBindValue(product);
    del.addBindValue(version);
    bool ok = del.exec();
    for (const InstallLogEntry &e : entries) {
        if (!ok)
            break;
        QSqlQuery q(db);
        q.prepare(QStringLiteral("INSERT INTO install_log(product, version, kind, target, meta) VALUES (?, ?, ?, ?, ?)"));
        q.addBindValue(product);
        q.addBindValue(version);
        q.addBindValue(e.kind);
        q.addBindValue(e.target);
        q.addBindValue(e.meta);
        ok = q.exec();
        if (!ok)
            m_error = q.lastError().text();
    }
    if (!ok || !db.commit()) {
        if (ok)
            m_error = db.lastError().text();
        db.rollback();
        return false;
    }
    return true;
}

QList<InstallLogEntry> StateDb::installLog(const QString &product, const QString &version) const
{
    QList<InstallLogEntry> out;
    QSqlQuery q(database());
    q.prepare(QStringLiteral("SELECT kind, target, meta FROM install_log WHERE product = ? AND version = ? ORDER BY id"));
    q.addBindValue(product);
    q.addBindValue(version);
    if (q.exec())
        while (q.next())
            out.append({q.value(0).toString(), q.value(1).toString(), q.value(2).toString()});
    return out;
}

bool StateDb::clearInstallLog(const QString &product, const QString &version)
{
    return replaceInstallLog(product, version, {});
}

} // namespace updraft
