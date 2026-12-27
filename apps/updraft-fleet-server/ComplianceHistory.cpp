#include "ComplianceHistory.h"

#include "updraft/db/Transaction.h"
#include "updraft/fleet/RuleException.h"

#include <array>
#include <map>
#include <set>

using updraft::fleet::RuleException;

bool ComplianceHistory::createTables() const
{
    return m_db.execute(R"(CREATE TABLE IF NOT EXISTS compliance_days (
        rule TEXT NOT NULL, day TEXT NOT NULL, passed INTEGER NOT NULL, failed INTEGER NOT NULL, unknown INTEGER NOT NULL, excepted INTEGER NOT NULL,
        PRIMARY KEY (rule, day)))");
}

bool ComplianceHistory::note(const Json& compliance, TimePoint now) const
{
    const std::string today = RuleException::day(now);
    updraft::db::Transaction tx(m_db);

    if (!tx.started())
    {
        return false;
    }

    for (const Json& r : compliance["rules"].array())
    {
        if (!m_db.execute(
                "INSERT INTO compliance_days(rule, day, passed, failed, unknown, excepted) VALUES (?,?,?,?,?,?) ON CONFLICT(rule, day) DO UPDATE SET "
                "passed = excluded.passed, failed = excluded.failed, unknown = excluded.unknown, excepted = excluded.excepted",
                {
                    r["id"].asString(), today, r["pass"].asInt(), r["fail"].asInt(), r["unknown"].asInt(),
                    r["excepted"].asInt()
                }))
        {
            return false;
        }
    }

    if (!m_db.execute("DELETE FROM compliance_days WHERE day < ?",
                      { RuleException::day(now - std::chrono::hours(24 * kKeptDays)) }))
    {
        return false;
    }

    return tx.commit();
}

ComplianceHistory::Json ComplianceHistory::read(const std::string& rule, const Json& rules) const
{
    std::set<std::string> wanted;

    for (const Json& r : rules["rules"].array())
    {
        wanted.insert(r["id"].asString());
    }

    std::map<std::string, std::array<std::int64_t, 4>> days;

    const std::string all =
        "SELECT rule, day, SUM(passed), SUM(failed), SUM(unknown), SUM(excepted) FROM compliance_days";
    const auto rows = rule.empty() ? m_db.query(all + " GROUP BY rule, day")
                                   : m_db.query(all + " WHERE rule = ? GROUP BY rule, day", { rule });
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        if (!wanted.contains(q.text(0)))
        {
            continue;
        }

        auto& sum = days[q.text(1)];
        for (int i = 0; i < 4; ++i)
        {
            sum[std::size_t(i)] += q.integer(i + 2);
        }
    }

    Json out = Json::Array{};

    for (const auto& [day, n] : days)
    {
        out.push(Json().set("day", day).set("pass", n[0]).set("fail", n[1]).set("unknown", n[2]).set("excepted", n[3]));
    }

    return Json().set("rule", rule).set("days", std::move(out));
}
