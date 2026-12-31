// +--------------------------------------------------------------------------------------------------+
// | File:        ForgottenMachines.h                                                                 |
// | Description: Machines an admin removed because they are gone for good.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"

#include <set>
#include <string>

// Machines an admin removed because they are gone for good. What the server kept about one is deleted; its install
// reports, command results with their output, and the record stay: staged rollouts are judged from them, and retention
// removes them. Until it reports again its reports don't count in the fleet summary, which is what the list here is
// for.
class ForgottenMachines
{
public:
    explicit ForgottenMachines(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;
    bool forget(const std::string& machine, updraft::base::TimePoint now) const; // everything or nothing
    void seen(const std::set<std::string>& machines) const;                      // they reported: they are back

private:
    updraft::db::Database& m_db;
};
