#include "RolloutResults.h"

#include <map>
#include <variant>

using updraft::base::Json;
using updraft::base::Time;
using updraft::base::TimePoint;
using updraft::db::Row;
using updraft::db::Rows;

Json RolloutResults::header(TimePoint now) const
{
    const auto last = m_db.scalar("SELECT COALESCE(MAX(id), 0) FROM reports");
    const std::int64_t mark = last && std::holds_alternative<std::int64_t>(*last) ? std::get<std::int64_t>(*last) : 0;
    Json json;

    return json.set("now", Time::toIso(now)).set("mark", mark);
}

// A failed health check reports the failure and then the way back; both say the version did not hold.
Json RolloutResults::version(const std::string& product, const std::string& version, std::int64_t after,
                             TimePoint now) const
{
    Json out = header(now); // before the rows: a report that arrives in between is seen again, not missed
    const auto rows = m_db.query(
        "SELECT id, machine, outcome, COALESCE(error_code, ''), COALESCE(kind, ''), received, version FROM reports "
        "WHERE product = ? AND id > ? AND COALESCE(kind, '') <> 'uninstall' AND (version = ? OR from_version = ?) ORDER BY id",
        { product, after, version, version });
    std::map<std::string, Json> latest;

    for (const Row& q : rows ? *rows : Rows{})
    {
        const bool back = q.text(4) == "rollback" && q.text(6) != version;

        if (!back && (q.text(6) != version || q.text(4) == "rollback"))
        {
            continue; // an update from V to something newer, or a way back to V
        }

        if (back && q.text(3) == "cancelled")
        {
            continue;
        }

        Json& one = latest[q.text(1)];

        if (one.isNull())
        {
            one.set("machine", q.text(1)).set("first", q.integer(0));
        }

        one.set("outcome", back ? std::string("rolledback") : q.text(2)).set("code", q.text(3)).set("at", q.text(5));
    }

    Json results = Json::Array{};

    for (auto& [id, m] : latest)
    {
        results.push(std::move(m));
    }

    return out.set("results", std::move(results));
}

Json RolloutResults::commands(const std::vector<std::string>& ids, TimePoint now) const
{
    Json out = header(now);
    Json known = Json::Array{};
    Json results = Json::Array{};

    for (const std::string& id : ids)
    {
        if (!m_db.queryRow("SELECT id FROM commands WHERE id = ?", { id }))
        {
            continue;
        }

        known.push(id);

        const auto rows = m_db.query(
            "SELECT machine, outcome, COALESCE(code, ''), COALESCE(final, 0), received FROM command_results WHERE command = ? ORDER BY machine",
            { id });
        for (const Row& q : rows ? *rows : Rows{})
        {
            results.push(Json()
                             .set("machine", q.text(0))
                             .set("command", id)
                             .set("outcome", q.text(1))
                             .set("code", q.text(2))
                             .set("final", q.integer(3) != 0)
                             .set("at", q.text(4)));
        }
    }

    return out.set("commands", std::move(known)).set("results", std::move(results));
}
