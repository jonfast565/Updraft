// +--------------------------------------------------------------------------------------------------+
// | File:        ReportStore.h                                                                       |
// | Description: Takes the entries of POST /v1/report and stores each one where it belongs: install  |
// |              reports and state snapshots here, telemetry in MachineStore, command results in     |
// |              CommandQueue.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CommandQueue.h"
#include "MachineStore.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"

#include <string>

// Takes the entries of POST /v1/report and stores each one where it belongs: install reports and state snapshots
// here, telemetry in MachineStore, command results in CommandQueue. Each entry runs in its own savepoint, so a
// malformed one is skipped without losing the others.
class ReportStore
{
public:
    ReportStore(updraft::db::Database& db, const MachineStore& machines, const CommandQueue& commands)
        : m_db(db),
          m_machines(machines),
          m_commands(commands)
    {}

    bool createTables(std::string* err) const;
    // How many of `reports` (a JSON array) were valid and stored.
    int store(const updraft::base::Json& reports, updraft::base::TimePoint now) const;

private:
    bool storeOne(const updraft::base::Json& entry, const std::string& now) const;
    bool storeReport(const updraft::base::Json& entry, const std::string& now) const;
    bool storeState(const updraft::base::Json& state, const std::string& now) const;

    updraft::db::Database& m_db;
    const MachineStore& m_machines;
    const CommandQueue& m_commands;
};
