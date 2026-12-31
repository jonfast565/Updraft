// +--------------------------------------------------------------------------------------------------+
// | File:        AbilityStore.h                                                                      |
// | Description: What each machine can't do with its system, as it said with its last report         |
// |              (fleet::Abilities).                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/db/Database.h"
#include "updraft/fleet/Abilities.h"
#include "updraft/fleet/Command.h"

#include <map>
#include <string>

// What each machine can't do with its system, as it said with its last report (fleet::Abilities). One that never said
// has no row: unknown, and not "everything".
class AbilityStore
{
public:
    explicit AbilityStore(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;
    void store(const std::string& machine, const updraft::base::Json& lacks) const;
    std::map<std::string, updraft::fleet::Abilities> all(const std::string& only = {}) const;

    // Why a command would do nothing: it names its machines, and none of them can do it. "" = it may do something.
    std::string refusal(const updraft::fleet::Command& c) const;

private:
    updraft::db::Database& m_db;
};
