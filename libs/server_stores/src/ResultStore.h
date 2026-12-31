// +--------------------------------------------------------------------------------------------------+
// | File:        ResultStore.h                                                                       |
// | Description: What machines answered to commands: how each ended, and what it printed.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "InstallLogs.h"
#include "OutputChunks.h"
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// What machines answered to commands: how each ended, and what it printed.
class ResultStore
{
public:
    explicit ResultStore(updraft::db::Database& db)
        : m_db(db),
          m_chunks(db),
          m_installs(db)
    {}

    static constexpr std::int64_t kMostLogs = 2000;
    bool storeResult(const updraft::base::Json& entry, const std::string& now) const;
    bool storeOutput(const updraft::base::Json& entry, const std::string& now) const;
    // nullopt when there is no such command.
    std::optional<updraft::base::Json> machines(const std::string& id) const;
    std::optional<updraft::base::Json> output(const std::string& id, const std::string& machine,
                                              std::int64_t after) const;
    // The runs of a scheduled script, newest first, at most kMaxJobs; machine "" = on all of them. nullopt: no such
    // command, or it has no schedule.
    std::optional<updraft::base::Json> runs(const std::string& id, const std::string& machine) const;
    static std::string taskOrSelf(const std::string& id); // the command that a run of a scheduled script belongs to
    static updraft::base::Json approversJson(const std::string& stored);
    static updraft::base::Json resultJson(const updraft::db::Row& q);

private:
    static updraft::base::Json resultExtras(const updraft::base::Json& o);
    std::string commandOf(const updraft::base::Json& result) const; // its id, or the one with its payload_sha256
    static updraft::db::Value approversOf(const updraft::base::Json& result);
    bool roomForLog(const std::string& id, const std::string& machine) const;

    updraft::db::Database& m_db;
    OutputChunks m_chunks;
    InstallLogs m_installs; // an install that a command started
};
