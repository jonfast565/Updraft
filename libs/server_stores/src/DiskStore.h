// +--------------------------------------------------------------------------------------------------+
// | File:        DiskStore.h                                                                         |
// | Description: The volumes and disks of each machine as it last sent them ({"type":"disks",        |
// |              machine, "report":DiskReport}, with report.disks on).                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "LastReports.h"
#include "updraft/db/Database.h"
#include "updraft/model/DiskReport.h"

// The volumes and disks of each machine as it last sent them ({"type":"disks", machine, "report":DiskReport}, with
// report.disks on).
class DiskStore : public LastReports<updraft::DiskReport>
{
public:
    explicit DiskStore(updraft::db::Database& db)
        : LastReports(db, "machine_disks")
    {}

    bool createTables() const;
};
