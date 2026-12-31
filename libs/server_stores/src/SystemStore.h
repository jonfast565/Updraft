// +--------------------------------------------------------------------------------------------------+
// | File:        SystemStore.h                                                                       |
// | Description: How the operating system's settings stand on each machine, as it last said          |
// |              ({"type":"system", machine, "report":SystemReport}, while system.apply isn't off    |
// |              there).                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "LastReports.h"
#include "updraft/db/Database.h"
#include "updraft/model/SystemReport.h"

// How the operating system's settings stand on each machine, as it last said ({"type":"system", machine,
// "report":SystemReport}, while system.apply isn't off there). What the agent did about them is in the machine's
// history (MachineChanges).
class SystemStore : public LastReports<updraft::SystemReport>
{
public:
    explicit SystemStore(updraft::db::Database& db)
        : LastReports(db, "machine_system")
    {}

    bool createTables() const;

private:
    void trim(updraft::SystemReport* report) const override { report->events.clear(); }
};
