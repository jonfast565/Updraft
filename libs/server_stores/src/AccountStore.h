// +--------------------------------------------------------------------------------------------------+
// | File:        AccountStore.h                                                                      |
// | Description: The local accounts of each machine as it last sent them ({"type":"accounts",        |
// |              machine, "report":AccountReport}, with report.accounts on).                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "LastReports.h"
#include "updraft/db/Database.h"
#include "updraft/model/AccountReport.h"

// The local accounts of each machine as it last sent them ({"type":"accounts", machine, "report":AccountReport}, with
// report.accounts on).
class AccountStore : public LastReports<updraft::AccountReport>
{
public:
    explicit AccountStore(updraft::db::Database& db)
        : LastReports(db, "machine_accounts")
    {}

    bool createTables() const;
};
