// +--------------------------------------------------------------------------------------------------+
// | File:        SystemStore.h                                                                       |
// | Description: How the operating system's settings stand on each machine, as it last said          |
// |              ({"type":"system", machine, "report":SystemReport}, while system.apply isn't off    |
// |              there).                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"
#include "updraft/model/SystemReport.h"

#include <map>
#include <string>

// How the operating system's settings stand on each machine, as it last said ({"type":"system", machine,
// "report":SystemReport}, while system.apply isn't off there). What the agent did about them is in the machine's
// history (MachineChanges).
class SystemStore
{
public:
    explicit SystemStore(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;
    // Whether it was valid. Without a report the machine doesn't keep them any more, and what was known goes.
    bool store(const updraft::base::Json& entry, const std::string& now) const;
    std::map<std::string, updraft::SystemReport> all(const std::string& only = {}) const; // by machine; without events

private:
    updraft::db::Database& m_db;
};
