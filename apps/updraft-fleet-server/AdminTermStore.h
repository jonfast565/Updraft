// +--------------------------------------------------------------------------------------------------+
// | File:        AdminTermStore.h                                                                    |
// | Description: Who is or was an administrator of a machine for a time ({"type":"admin_terms",      |
// |              machine, "terms":[AdminTerm]}).                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AlertDesk.h"

#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"
#include "updraft/model/AdminTerm.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

// Who is or was an administrator of a machine for a time ({"type":"admin_terms", machine, "terms":[AdminTerm]}). A
// machine sends all it remembers; what it has forgotten stays here until it is old. One that began and ended while the
// machine was offline is news like any other.
class AdminTermStore
{
public:
    static constexpr std::chrono::hours kNews{ 1 }; // so long it is there for an alert, also when it is over already
    static constexpr std::chrono::hours kNewsOfAdded{ 24 };
    static constexpr std::size_t kMostShown = 20; // of a machine

    explicit AdminTermStore(updraft::db::Database& db)
        : m_db(db)
    {}

    bool createTables() const;
    bool store(const updraft::base::Json& entry, const std::string& now) const; // whether it was valid
    std::map<std::string, std::vector<updraft::AdminTerm>>
    all(const std::string& only = {}) const; // by machine, the newest first
    std::vector<AlertDesk::Event> events(updraft::base::TimePoint now) const;
    std::int64_t removeOld(const std::string& before, std::int64_t most) const; // how many; -1 = the database refused

private:
    updraft::db::Database& m_db;
};
