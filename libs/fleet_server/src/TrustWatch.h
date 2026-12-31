// +--------------------------------------------------------------------------------------------------+
// | File:        TrustWatch.h                                                                        |
// | Description: Notices machines that don't get to know who may sign: they refuse a trust file, or  |
// |              say more than a day after it was published that they still have an older one.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AlertEvent.h"
#include "UpdateFolder.h"

#include "updraft/base/Time.h"
#include "updraft/db/Database.h"

#include <cstdint>
#include <string>
#include <vector>

// Notices machines that don't get to know who may sign: they refuse a trust file, or say more than a day after it was
// published that they still have an older one. A machine that is off is neither: it says nothing. Called with the
// server's lock held.
class TrustWatch
{
public:
    static constexpr std::chrono::hours kGrace{ 24 };

    TrustWatch(updraft::db::Database& db, const UpdateFolder& updates)
        : m_db(db),
          m_updates(updates)
    {}

    static bool createTables(updraft::db::Database& db);
    std::vector<AlertEvent> events(updraft::base::TimePoint now);

private:
    void look(updraft::base::TimePoint now); // at the published file, when it is another one
    updraft::db::Database& m_db;
    const UpdateFolder& m_updates;
    std::string m_seen;         // Trust::seenAs() of it
    std::int64_t m_serial = -1; // -1 = there is none
    std::string m_since;        // when this server first saw it
};
