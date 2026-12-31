// +--------------------------------------------------------------------------------------------------+
// | File:        ComplianceHistory.h                                                                 |
// | Description: How many machines passed, failed, could not tell or were excepted, per rule and UTC |
// |              day.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"

#include <chrono>
#include <optional>
#include <string>

// How many machines passed, failed, could not tell or were excepted, per rule and UTC day. Counts only: it says nothing
// about a machine. A day holds what was so when it was last counted; days the server did not run are missing.
class ComplianceHistory
{
public:
    using Json = updraft::base::Json;
    using TimePoint = updraft::base::TimePoint;
    static constexpr int kKeptDays = 400;
    static constexpr std::chrono::minutes kEvery{ 15 };

    explicit ComplianceHistory(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;
    // `compliance`: MachineStore::compliance(). All rules or none, and what is too old goes.
    bool note(const Json& compliance, TimePoint now) const;
    // {"days":[{day, pass, fail, unknown, excepted}]}, oldest first, for one rule or ("") all of `rules` together
    // (MachineStore::rules()): those that are gone don't count.
    Json read(const std::string& rule, const Json& rules) const;

private:
    updraft::db::Database& m_db;
};
