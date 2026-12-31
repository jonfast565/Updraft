// +--------------------------------------------------------------------------------------------------+
// | File:        ScheduleList.h                                                                      |
// | Description: The scripts with times of their own, and which machines still hold them.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/db/Database.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

// The scripts with times of their own, and which machines still hold them. What a machine said last decides, not the
// last day alone: one that was stopped everywhere has ended.
//   GET /admin/schedules[?ended=1]  -> {"schedules":[{id, name, schedule, issued, expires, runs_until, account,
//   targets, active, open,
//                                        machines:{scheduled, paused, stopped, ended, refused, silent},
//                                        last_run?, last:{applied, running, failed}}]}
//   all that are active, or with ended the others that are still kept; newest first, without a limit of its own
//   (CommandQueue::kMaxStored). silent: named machines that never answered. open: one may still take it. last: how the
//   latest run of each machine went.
class ScheduleList
{
public:
    explicit ScheduleList(updraft::db::Database& db)
        : m_db(db)
    {}

    updraft::base::Json list(updraft::base::TimePoint now, bool ended) const;

    struct State
    {
        std::int64_t scheduled = 0;
        std::int64_t paused = 0;
        std::int64_t stopped = 0;
        std::int64_t ended = 0;
        std::int64_t refused = 0;
        std::int64_t answered = 0;

        std::int64_t holding() const { return scheduled + paused; }

        void add(const std::string& outcome, const std::string& code, std::int64_t machines);
    };

    // Of these commands, by id; one that nobody answered is missing.
    std::map<std::string, State> states(const std::vector<std::string>& ids) const;

    struct Standing
    {
        std::int64_t silent = 0;
        bool open = false;
        bool active = false;
    };

    static Standing standing(const State& s, const updraft::base::Json& targets, const std::string& expires,
                             const std::string& runsUntil, updraft::base::TimePoint now);

private:
    struct Last
    {
        std::int64_t applied = 0;
        std::int64_t running = 0;
        std::int64_t failed = 0;
        std::string at;
    };

    std::map<std::string, Last> lastRuns(const std::vector<std::string>& ids) const;
    static std::optional<std::string> issued(const std::string& envelope);
    static std::string marks(std::size_t n);

    updraft::db::Database& m_db;
};
