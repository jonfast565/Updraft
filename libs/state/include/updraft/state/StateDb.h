#pragma once
#include "updraft/state/Export.h"
#include "updraft/core/JournalTypes.h"
#include "updraft/db/Database.h"

#include <QDateTime>
#include <QList>
#include <QString>
#include <QVariant>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace updraft {

struct UPDRAFT_STATE_EXPORT ProductRecord {
    QString name;
    QString installDir;
    QString channel = QStringLiteral("stable");
    QString installedVersion;
    QString previousVersion;
    QString state = QStringLiteral("idle");
    QDateTime updatedAt;
};

struct UPDRAFT_STATE_EXPORT DownloadRecord {
    int id = 0;
    std::string url;
    std::string dest;            // UTF-8 path
    std::int64_t size = -1;
    std::int64_t received = 0;
    std::string sha256;
    std::string state;           // queued | active | paused | done | failed
    int attempts = 0;
    std::string lastError;
};

struct UPDRAFT_STATE_EXPORT JobRecord {
    int id = 0;
    QString product;
    QString kind;      // install | update | rollback | uninstall
    QString fromVer;
    QString toVer;
    QString state;     // running | succeeded | failed | rolledback
    double progress = 0;
    QString phase;
    QString error;
    QDateTime started;
    QDateTime finished;   // invalid while running
    double seconds() const { return started.isValid() && finished.isValid() ? started.msecsTo(finished) / 1000.0 : -1; }
};

struct UPDRAFT_STATE_EXPORT EventRecord {
    QDateTime ts;
    QString level;
    QString product;
    QString message;
};

// Local state on a db::Database (SQLite by default; WAL mode + foreign keys are enabled on open). One instance per
// thread: a connection is not thread-safe.
class UPDRAFT_STATE_EXPORT StateDb {
public:
    StateDb();
    ~StateDb();
    StateDb(const StateDb &) = delete;
    StateDb &operator=(const StateDb &) = delete;

    static int latestSchemaVersion();

    // Opens (creating if needed) the SQLite file at `path` and migrates to `targetVersion` (default: latest).
    bool open(const QString &path, int targetVersion = -1);
    // Same for a database url ("sqlite:///path", "postgres://...").
    bool openUrl(const QString &url, int targetVersion = -1);
    void close();
    bool isOpen() const;
    QString lastError() const { return m_error; }
    int schemaVersion() const;

    // settings
    QVariant setting(const QString &key, const QVariant &def = {}) const;
    bool setSetting(const QString &key, const QVariant &value);

    // policy (monotonic serial)
    enum class PolicyStore { Stored, Unchanged, RejectedOlder, RejectedConflict, Error };
    PolicyStore storePolicy(qint64 serial, const QByteArray &json, const QString &etag = {});
    std::optional<qint64> currentPolicySerial() const;
    QByteArray currentPolicyJson() const;

    // products
    bool upsertProduct(const ProductRecord &p);
    std::optional<ProductRecord> product(const QString &name) const;
    QList<ProductRecord> products() const;

    // downloads (resume across restarts). Request headers (auth) are never persisted.
    int createDownload(const std::string &url, const std::string &dest, std::int64_t size, const std::string &sha256);
    bool updateDownload(int id, std::int64_t received, const std::string &state, int attempts, const std::string &lastError = {});
    std::optional<DownloadRecord> download(int id) const;
    std::vector<DownloadRecord> unfinishedDownloads() const;

    // jobs + write-ahead journal (one journal row per script instruction)
    int createJob(const QString &product, const QString &kind, const QString &fromVer, const QString &toVer);
    bool updateJob(int id, const QString &state, const QString &phase = {}, double progress = 0, const QString &error = {});
    std::optional<JobRecord> job(int id) const;
    QList<JobRecord> jobsInState(const QString &state) const;
    QList<JobRecord> recentJobs(int limit = 50) const;                 // newest first
    // How long installing this product usually takes: the median of its last few successful jobs, or -1.
    double typicalJobSeconds(const QString &product) const;
    // When `version` of `product` last finished installing successfully (any job kind); invalid if never.
    QDateTime lastInstalled(const QString &product, const QString &version) const;
    bool appendJournal(int jobId, int seq, const QString &op, const QString &argsJson, const QString &undoJson,
                       const QString &status);
    bool setJournalStatus(int jobId, int seq, const QString &status);
    QList<JournalEntry> journal(int jobId) const;
    bool clearJournal(int jobId);

    // install log: what a version installed, drives automatic uninstall
    bool replaceInstallLog(const QString &product, const QString &version, const QList<InstallLogEntry> &entries);
    QList<InstallLogEntry> installLog(const QString &product, const QString &version) const; // insertion order
    bool clearInstallLog(const QString &product, const QString &version);

    // events
    bool addEvent(const QString &level, const QString &product, const QString &message);
    QList<EventRecord> recentEvents(int limit = 100) const;

    // fleet report outbox: kept while the report server is unreachable, at most `cap` (the oldest are dropped)
    bool queueReport(const std::string &json, int cap);
    std::vector<std::pair<std::int64_t, std::string>> pendingReports(int limit) const;   // oldest first
    bool dropReports(const std::vector<std::int64_t> &ids);
    int pendingReportCount() const;

    // The connection, for callers that need raw SQL (tests, maintenance). Only valid while open.
    db::Database &connection() const { return *m_db; }

private:
    bool run(std::string_view sql, const db::Params &params = {});
    std::optional<db::Rows> select(std::string_view sql, const db::Params &params = {}) const;

    std::unique_ptr<db::Database> m_db;
    mutable QString m_error;
};

} // namespace updraft
