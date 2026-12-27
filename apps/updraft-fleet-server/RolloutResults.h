// +--------------------------------------------------------------------------------------------------+
// | File:        RolloutResults.h                                                                    |
// | Description: What the machines reported about one staged rollout, read-only, for the console and |
// |              updraftctl to judge.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"

#include <string>
#include <vector>

// What the machines reported about one staged rollout, read-only, for the console and updraftctl to judge. The server
// keeps no plan, decides nothing and cannot advance a ring: it holds no key.
//
//   GET /admin/rollout?product=P&version=V&after=N
//     -> {"now", "mark", "results":[{machine, first, outcome: succeeded|failed|rolledback|awaiting-approval, code,
//     at}]}
//        each machine's latest attempt at V (or its going back from V) among the reports after number N. "first" is the
//        number of its first one, "mark" the newest report there is.
//   GET /admin/rollout?commands=a,b,c
//     -> {"now", "mark", "commands":[the ids it has], "results":[{machine, command, outcome, code, final, at}]}
class RolloutResults
{
public:
    static constexpr std::size_t kMaxCommands = 100;

    explicit RolloutResults(updraft::db::Database& db)
        : m_db(db)
    {}

    updraft::base::Json version(const std::string& product, const std::string& version, std::int64_t after,
                                updraft::base::TimePoint now) const;
    updraft::base::Json commands(const std::vector<std::string>& ids, updraft::base::TimePoint now) const;

private:
    updraft::base::Json header(updraft::base::TimePoint now) const;
    updraft::db::Database& m_db;
};
