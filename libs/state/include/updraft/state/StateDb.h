#pragma once
#include "updraft/state/Export.h"
#include "updraft/db/Database.h"

#include "updraft/base/Time.h"

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace updraft
{

struct UPDRAFT_STATE_EXPORT ProductRecord
{
    std::string name;
    std::string installDir;
    std::string channel = "stable";
    std::string installedVersion;
    std::string previousVersion;
    std::string state = "idle";
    std::optional<base::TimePoint> updatedAt;
};

struct UPDRAFT_STATE_EXPORT DownloadRecord
{
    int id = 0;
    std::string url;
    std::string dest; // UTF-8 path
    std::int64_t size = -1;
    std::int64_t received = 0;
    std::string sha256;
    std::string state; // queued | active | paused | done | failed
    int attempts = 0;
    std::string lastError;
};

struct UPDRAFT_STATE_EXPORT JobRecord
{
    int id = 0;
    std::string product;
    std::string kind; // install | update | rollback | uninstall
    std::string fromVer;
    std::string toVer;
    std::string state; // running | succeeded | failed | rolledback
    double progress = 0;
    std::string phase;
    std::string error;
    std::optional<base::TimePoint> started;
    std::optional<base::TimePoint> finished; // empty while running

    double seconds() const
    {
        return started && finished ? std::chrono::duration<double>(*finished - *started).count() : -1;
    }
};

// One write-ahead journal row: an installer instruction and how to undo it.
struct UPDRAFT_STATE_EXPORT JournalRow
{
    int jobId = 0;
    int seq = 0;
    std::string op;
    std::string argsJson;
    std::string undoJson; // JSON array of undo actions, applied in reverse order
    std::string status;   // pending | done | undone | irreversible
};

// One thing a version installed (file, dir, envvar, ...), for uninstalling it later.
struct UPDRAFT_STATE_EXPORT InstallLogRow
{
    std::string kind;
    std::string target;
    std::string meta;
};

struct UPDRAFT_STATE_EXPORT EventRecord
{
    std::optional<base::TimePoint> ts;
    std::string level;
    std::string product;
    std::string message;
};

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

    // products
    bool upsertProduct(const ProductRecord& p);
    std::optional<ProductRecord> product(const std::string& name) const;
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

    // What removal job `jobId` did is final, all of it or nothing: the job succeeded and can't be rolled back any more, and `product` is forgotten
    // with its install logs and the settings called "<name>.<product>".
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
    bool run(std::string_view sql, const db::Params& params = {});
    std::optional<db::Rows> select(std::string_view sql, const db::Params& params = {}) const;

    std::unique_ptr<db::Database> m_db;
    mutable std::string m_error;
};

} // namespace updraft
