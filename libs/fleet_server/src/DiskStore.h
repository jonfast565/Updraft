// +--------------------------------------------------------------------------------------------------+
// | File:        DiskStore.h                                                                         |
// | Description: The volumes and disks of each machine as it last sent them ({"type":"disks",        |
// |              machine, "report":DiskReport}, with report.disks on).                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"
#include "updraft/model/DiskReport.h"

#include <map>
#include <string>

// The volumes and disks of each machine as it last sent them ({"type":"disks", machine, "report":DiskReport}, with
// report.disks on).
class DiskStore
{
public:
    explicit DiskStore(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;
    // Whether it was valid. Without a report the machine's owner turned it off, and what was known goes.
    bool store(const updraft::base::Json& entry, const std::string& now) const;
    std::map<std::string, updraft::DiskReport> all(const std::string& only = {}) const; // by machine

private:
    updraft::db::Database& m_db;
};
