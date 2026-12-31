// +--------------------------------------------------------------------------------------------------+
// | File:        StateDb.h                                                                           |
// | Description: Local state on a db::Database (SQLite by default; WAL mode + foreign keys are       |
// |              enabled on open).                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"
#include "updraft/state/DownloadRecord.h"
#include "updraft/state/EventRecord.h"
#include "updraft/state/Export.h"
#include "updraft/state/InstallLogRow.h"
#include "updraft/state/JobRecord.h"
#include "updraft/state/JournalRow.h"
#include "updraft/state/ProductRecord.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace updraft
{

// Local state on a db::Database (SQLite by default; WAL mode + foreign keys are enabled on open). One instance per
// thread: a connection is not thread-safe.
class UPDRAFT_STATE_EXPORT StateDb
{
public:
    StateDb();
    ~StateDb();
    StateDb(const StateDb&) = delete;
    StateDb& operator=(const StateDb&) = delete;

    static int latestSchemaVersion();

    // Opens (creating if needed) the SQLite file at `path` and migrates to `targetVersion` (default: latest).
    bool open(const std::string& path, int targetVersion = -1);
    // Same for a database url ("sqlite:///path", "postgres://...").
    bool openUrl(const std::string& url, int targetVersion = -1);
    void close();
    bool isOpen() const;

    std::string lastError() const { return m_error; }

    int schemaVersion() const;

    // settings: text ("" when absent or cleared)
    std::string setting(const std::string& key) const;
    std::optional<std::string>
    readSetting(const std::string& key) const; // nullopt when it could not be read, "" when there is none
    bool setSetting(const std::string& key, const std::string& value);
    // The setting as a whole decimal number: 0 when absent, empty or anything else.
    std::int64_t settingNumber(const std::string& key) const;

    // The policy in use. Which serial may follow which is AcceptedSerials' to say.
    bool storePolicy(std::int64_t serial, const std::string& json, const std::string& etag = {});
    std::optional<std::int64_t> currentPolicySerial() const;
    std::string currentPolicyJson() const;
    bool forgetPolicy(); // as if there had never been one

    // products
    bool upsertProduct(const ProductRecord& p);
    std::optional<ProductRecord> product(const std::string& name) const;
    ProductRecord productOrNew(const std::string& name) const; // a new one has only its name
    std::vector<ProductRecord> products() const;

    // downloads (resume across restarts). Request headers (auth) are never persisted.
    int createDownload(const std::string& url, const std::string& dest, std::int64_t size, const std::string& sha256);
    bool updateDownload(int id, std::int64_t received, const std::string& state, int attempts,
                        const std::string& lastError = {});
    std::optional<DownloadRecord> download(int id) const;
    std::vector<DownloadRecord> unfinishedDownloads() const;

    // jobs + write-ahead journal (one journal row per script instruction)
    int createJob(const std::string& product, const std::string& kind, const std::string& fromVer,
                  const std::string& toVer);
    bool updateJob(int id, const std::string& state, const std::string& phase = {}, double progress = 0,
                   const std::string& error = {});
    std::optional<JobRecord> job(int id) const;
    std::vector<JobRecord> jobsInState(const std::string& state) const;
    std::vector<JobRecord> recentJobs(int limit = 50) const; // newest first
    // How long installing (not removing) this product usually takes: the median of its last few successful jobs, or -1.
    double typicalJobSeconds(const std::string& product) const;
    // When `version` of `product` last finished installing successfully (any job kind); empty if never.
    std::optional<base::TimePoint> lastInstalled(const std::string& product, const std::string& version) const;
    bool appendJournal(int jobId, int seq, const std::string& op, const std::string& argsJson,
                       const std::string& undoJson, const std::string& status);
    bool setJournalStatus(int jobId, int seq, const std::string& status);
    std::vector<JournalRow> journal(int jobId) const;
    bool clearJournal(int jobId);

    // install log: what a version installed, drives automatic uninstall
    bool replaceInstallLog(const std::string& product, const std::string& version,
                           const std::vector<InstallLogRow>& entries);
    std::vector<InstallLogRow> installLog(const std::string& product,
                                          const std::string& version) const; // insertion order
    bool clearInstallLog(const std::string& product, const std::string& version);

    // What removal job `jobId` did is final, all of it or nothing: the job succeeded and can't be rolled back any more,
    // and `product` is forgotten with its install logs and the settings called "<name>.<product>".
    bool removeProduct(int jobId, const std::string& product, const std::vector<std::string>& settings);

    // events
    static constexpr int kMaxEvents = 5000; // the oldest go first
    bool addEvent(const std::string& level, const std::string& product, const std::string& message);
    std::vector<EventRecord> recentEvents(int limit = 100) const;

    // fleet report outbox: kept while the report server is unreachable, at most `cap` (the oldest are dropped)
    bool queueReport(const std::string& json, int cap);
    std::vector<std::pair<std::int64_t, std::string>> pendingReports(int limit) const; // oldest first
    bool dropReports(const std::vector<std::int64_t>& ids);
    int pendingReportCount() const;

    // The connection, for callers that need raw SQL (tests, maintenance). Only valid while open.
    db::Database& connection() const { return *m_db; }

private:
    static std::string now();

    bool run(std::string_view sql, const db::Params& params = {});
    std::optional<db::Rows> select(std::string_view sql, const db::Params& params = {}) const;

    std::unique_ptr<db::Database> m_db;
    mutable std::string m_error;
};

} // namespace updraft
