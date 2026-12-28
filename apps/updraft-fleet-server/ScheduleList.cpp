#include "ScheduleList.h"

#include "CommandQueue.h"

#include <algorithm>

using updraft::base::Json;
using updraft::base::Time;
using updraft::base::TimePoint;
using updraft::db::Row;
using updraft::db::Rows;

std::string ScheduleList::marks(std::size_t n)
{
    std::string out;

    for (std::size_t i = 0; i < n; ++i)
    {
        out += i ? ",?" : "?";
    }

    return out;
}

void ScheduleList::State::add(const std::string& outcome, const std::string& code, std::int64_t machines)
{
    answered += machines;

    if (code == "scheduled")
    {
        scheduled += machines;
    }
    else if (code == "task-paused")
    {
        paused += machines;
    }
    else if (code == "task-stopped")
    {
        stopped += machines;
    }
    else if (code == "task-ended" || code == "task-missed")
    {
        ended += machines;
    }
    else if (outcome != "applied")
    {
        refused += machines;
    }
}

std::map<std::string, ScheduleList::State> ScheduleList::states(const std::vector<std::string>& ids) const
{
    std::map<std::string, State> out;

    if (ids.empty())
    {
        return out;
    }

    const auto rows =
        m_db.query("SELECT command, outcome, COALESCE(code, ''), COUNT(*) FROM command_results WHERE command IN (" +
                       marks(ids.size()) + ") GROUP BY command, outcome, COALESCE(code, '')",
                   updraft::db::Params(ids.begin(), ids.end()));
    for (const Row& r : rows ? *rows : Rows{})
    {
        out[r.text(0)].add(r.text(1), r.text(2), r.integer(3));
    }

    return out;
}

// The latest run of each machine is the one with the highest id: a slot is written as a time in UTC. Machines in
// different time zones have different slots, so they are not grouped by run.
std::map<std::string, ScheduleList::Last> ScheduleList::lastRuns(const std::vector<std::string>& ids) const
{
    std::map<std::string, Last> out;

    if (ids.empty())
    {
        return out;
    }

    const auto rows = m_db.query(
        "SELECT r.parent, CASE WHEN r.outcome <> 'applied' THEN 'failed' WHEN COALESCE(r.final, 0) = 0 THEN 'running' ELSE 'applied' END AS o, COUNT(*), MAX(COALESCE(r.started, r.received)) "
        "FROM (SELECT MAX(command) AS command, machine FROM command_results WHERE parent IN (" +
            marks(ids.size()) +
            ") GROUP BY parent, machine) l "
            "JOIN command_results r ON r.command = l.command AND r.machine = l.machine GROUP BY r.parent, o",
        updraft::db::Params(ids.begin(), ids.end()));
    for (const Row& r : rows ? *rows : Rows{})
    {
        Last& last = out[r.text(0)];

        (r.text(1) == "failed" ? last.failed : r.text(1) == "running" ? last.running : last.applied) = r.integer(2);
        last.at = std::max(last.at, r.text(3));
    }

    return out;
}

ScheduleList::Standing ScheduleList::standing(const State& s, const Json& targets, const std::string& expires,
                                              const std::string& runsUntil, TimePoint now)
{
    Standing out;
    const auto valid = Time::parseIso(expires);
    const auto until = Time::parseIso(runsUntil);
    const bool many = targets["all"].asBool() || targets["host_groups"].size() > 0;

    if (!many)
    {
        out.silent = std::max<std::int64_t>(0, std::int64_t(targets["machines"].size()) - s.answered);
    }

    out.open = valid && *valid > now && (many || out.silent > 0);
    out.active = until && *until > now && (s.holding() > 0 || out.open);
    return out;
}

// Its own word for when it was signed: "every 6 hours" counts from there, not from when it came here.
std::optional<std::string> ScheduleList::issued(const std::string& envelope)
{
    std::string why;
    const auto queue = CommandQueue::open(envelope, &why);

    return queue ? std::optional(Time::toIso(queue->issued)) : std::nullopt;
}

Json ScheduleList::list(TimePoint now, bool ended) const
{
    const auto rows = m_db.query(
        "SELECT id, product, schedule, received, expires, COALESCE(runs_until, ''), account, targets, envelope FROM commands WHERE schedule IS NOT NULL ORDER BY received DESC, id");
    std::vector<std::string> ids;

    for (const Row& q : rows ? *rows : Rows{})
    {
        ids.push_back(q.text(0));
    }

    auto known = states(ids);
    auto last = lastRuns(ids);
    Json list = Json::Array{};

    for (const Row& q : rows ? *rows : Rows{})
    {
        const State& state = known[q.text(0)];
        const Json targets = Json::parse(q.text(7)).value_or(Json());
        const Standing at = standing(state, targets, q.text(4), q.text(5), now);

        if (at.active == ended)
        {
            continue;
        }

        const Last& one = last[q.text(0)];
        Json json =
            Json()
                .set("id", q.text(0))
                .set("name", q.text(1))
                .set("schedule", Json::parse(q.text(2)).value_or(Json()))
                .set("issued", issued(q.text(8)).value_or(q.text(3)))
                .set("expires", q.text(4))
                .set("runs_until", q.text(5))
                .set("account", q.text(6))
                .set("targets", targets)
                .set("active", at.active)
                .set("open", at.open)
                .set("machines", Json()
                                     .set("scheduled", state.scheduled)
                                     .set("paused", state.paused)
                                     .set("stopped", state.stopped)
                                     .set("ended", state.ended)
                                     .set("refused", state.refused)
                                     .set("silent", at.silent))
                .set("last", Json().set("applied", one.applied).set("running", one.running).set("failed", one.failed));

        if (!one.at.empty())
        {
            json.set("last_run", one.at);
        }

        list.push(std::move(json));
    }

    return Json().set("schedules", std::move(list));
}
