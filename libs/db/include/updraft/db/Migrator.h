// +--------------------------------------------------------------------------------------------------+
// | File:        Migrator.h                                                                          |
// | Description: Versioned schema: step i holds the statements that take the schema from version i   |
// |              to i+1.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/db/Database.h"

#include <string>

namespace updraft::db
{

// Versioned schema: step i holds the statements that take the schema from version i to i+1. Applied in one
// transaction per step; refuses a database newer than the steps.
class UPDRAFT_DB_EXPORT Migrator
{
public:
    using Step = std::vector<std::string>;

    explicit Migrator(std::vector<Step> steps)
        : m_steps(std::move(steps))
    {}

    int latestVersion() const { return static_cast<int>(m_steps.size()); }

    int currentVersion(Database& db) const;
    bool migrate(Database& db, int target, std::string* err) const;

private:
    std::vector<Step> m_steps;
};

} // namespace updraft::db
