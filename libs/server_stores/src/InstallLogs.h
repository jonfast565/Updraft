// +--------------------------------------------------------------------------------------------------+
// | File:        InstallLogs.h                                                                       |
// | Description: What installs printed, of machines that send it (report.install_logs): one log for  |
// |              each job.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "OutputChunks.h"
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

// What installs printed, of machines that send it (report.install_logs): one log for each job.
class InstallLogs
{
public:
    explicit InstallLogs(updraft::db::Database& db)
        : m_db(db),
          m_chunks(db)
    {}

    static constexpr int kMaxInstallLogs = 50; // listed per machine, newest first
    bool storeInstallLog(const updraft::base::Json& entry, const std::string& now) const;
    updraft::base::Json installs(const std::string& machine) const;
    std::optional<updraft::base::Json> installOutput(const std::string& machine, const std::string& log,
                                                     std::int64_t after) const;
    bool installEnded(const std::string& machine, const std::string& log, bool* truncated) const;

private:
    updraft::db::Database& m_db;
    OutputChunks m_chunks;
};
