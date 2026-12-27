// +--------------------------------------------------------------------------------------------------+
// | File:        AccountStore.h                                                                      |
// | Description: The local accounts of each machine as it last sent them ({"type":"accounts",        |
// |              machine, "report":AccountReport}, with report.accounts on).                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"
#include "updraft/model/AccountReport.h"

#include <map>
#include <string>

// The local accounts of each machine as it last sent them ({"type":"accounts", machine, "report":AccountReport}, with
// report.accounts on).
class AccountStore
{
public:
    explicit AccountStore(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;
    // Whether it was valid. Without a report the machine's owner turned it off, and what was known goes.
    bool store(const updraft::base::Json& entry, const std::string& now) const;
    std::map<std::string, updraft::AccountReport> all(const std::string& only = {}) const; // by machine

private:
    updraft::db::Database& m_db;
};
