// +--------------------------------------------------------------------------------------------------+
// | File:        Retention.h                                                                         |
// | Description: Removes what is older than the owner's limits, one small batch per step(), so the   |
// |              caller can let requests in between.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "RemovedData.h"
#include "RetentionPolicy.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"

#include <cstdint>
#include <string>
#include <vector>

// Removes what is older than the owner's limits, one small batch per step(), so the caller can let requests in between.
//
// Never removed, however old: rules, the latest snapshot and facts of each machine, its newest report and newest
// successful report per product, a command that has not expired, the command with the highest serial (the next push
// counts on from it), and the newest entry of the server's record. Work that never reported its end counts as given up
// once its command has expired and nothing was heard of it for the whole age; the cap never takes its output. A command
// stays as long as output of it is stored, so "keep output forever" holds for the command it belongs to.
class Retention
{
public:
    struct Counts
    {
        std::int64_t outputs = 0;
        std::int64_t outputBytes = 0;
        std::int64_t commands = 0;
        std::int64_t results = 0;
        std::int64_t installs = 0;
        std::int64_t reports = 0;
        std::int64_t audit = 0;
        std::int64_t changes = 0;
        std::int64_t help = 0;
        std::int64_t overCapBytes = 0; // still over the cap: what is left belongs to jobs that have not ended

        bool any() const { return outputs + commands + results + installs + reports + audit + changes + help > 0; }

        updraft::base::Json toJson() const;
    };

    static constexpr std::int64_t kOutputRows = 200; // chunks per batch, at most 20 KiB each
    static constexpr std::int64_t kRows = 500;       // rows per batch elsewhere
    static constexpr std::int64_t kFreePages = 256;  // pages given back per batch, and left free for the next writes
    static constexpr int kLongestPauseDays = 1;      // a job may be paused this long: not silence
    static constexpr int kMarkerDays = 365; // how long "this was removed" is remembered for commands and installs

    Retention(updraft::db::Database& db, RetentionPolicy policy)
        : m_db(db),
          m_policy(policy),
          m_removed(db, policy)
    {}

    // Before any table exists: a new SQLite file is set up so that it can shrink while the server runs. A file that has
    // tables is left alone (changing it means rewriting it whole).
    static void prepareStorage(updraft::db::Database& db);
    bool createTables(std::string* err) const;

    // One batch; true while there is more to do. After false, counts() and error() describe the whole sweep and the
    // next step() starts another.
    bool step(updraft::base::TimePoint now);

    const Counts& counts() const { return m_counts; }

    const std::string& error() const { return m_error; } // why the sweep ended early; "" when it did not

    const RetentionPolicy& policy() const { return m_policy; }

private:
    struct Log
    {
        std::string id;
        std::string machine;
        std::int64_t bytes = 0;
        std::string last;
        bool ended = true;
    };

    using Phase = std::int64_t (Retention::*)(); // rows dealt with; 0 = this phase is done, -1 = the database refused

    static const std::vector<Phase>& phases();
    void restart(updraft::base::TimePoint now);
    std::string cutoff(int days) const;
    std::int64_t agedOutput();
    std::int64_t cappedOutput();
    std::int64_t commands();
    std::int64_t orphanResults();
    std::int64_t installs();
    std::int64_t reports();
    std::int64_t audit();
    std::int64_t changes();
    std::int64_t help();
    std::int64_t markers();
    std::int64_t freeSpace();
    static std::string ended();
    static std::string givenUp();
    std::int64_t findAgedLogs();
    bool findOldestLogs(std::int64_t excess);
    std::int64_t removeLogs(const updraft::fleet::Removed& why);
    bool removeCommand(const std::string& id, const std::string& action, const updraft::base::Json& targets);
    std::int64_t fail();

    updraft::db::Database& m_db;
    RetentionPolicy m_policy;
    RemovedData m_removed;
    std::size_t m_phase = 0;
    bool m_running = false;
    updraft::base::TimePoint m_now{};
    std::string m_stamp;
    std::string m_error;
    Counts m_counts;
    std::vector<Log> m_logs; // finished logs chosen for removal, the next one last
    // where the walk over command_output is
    std::string m_logId;
    std::string m_logMachine;
    // where the walk over command_results is
    std::string m_resultCommand;
    std::string m_resultMachine;
    std::int64_t m_reportId = 0; // ...and over reports
};
