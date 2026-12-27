#include "ExceptionStore.h"

#include <algorithm>

using updraft::fleet::ComplianceRule;

bool ExceptionStore::createTables() const
{
    return m_db.execute(R"(CREATE TABLE IF NOT EXISTS rule_exceptions (
        rule TEXT NOT NULL, machine TEXT NOT NULL, reason TEXT NOT NULL, last_day TEXT NOT NULL, made TEXT NOT NULL, made_by TEXT NOT NULL,
        PRIMARY KEY (rule, machine)))");
}

ExceptionStore::Map ExceptionStore::all() const
{
    Map out;

    const auto rows = m_db.query("SELECT rule, machine, reason, last_day, made, made_by FROM rule_exceptions");
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        out[{ q.text(0), q.text(1) }] = { q.text(0), q.text(1), q.text(2), q.text(3), q.text(5), q.text(4) };
    }

    return out;
}

ExceptionStore::Map ExceptionStore::inForce(TimePoint now) const
{
    Map out = all();
    std::erase_if(out,
                  [&](const auto& e)
                  {
                      return !e.second.inForce(now);
                  });
    return out;
}

bool ExceptionStore::save(const RuleException& e, std::string* why) const
{
    const auto have =
        m_db.query("SELECT COUNT(*) FROM rule_exceptions WHERE NOT (rule = ? AND machine = ?)", { e.rule, e.machine });
    if (!have || have->empty() || (*have)[0].integer(0) >= kMax)
    {
        *why = "the server keeps at most " + std::to_string(kMax) + " exceptions";
        return false;
    }

    *why = "the server could not save it";
    return m_db.execute(
        "INSERT INTO rule_exceptions(rule, machine, reason, last_day, made, made_by) VALUES (?,?,?,?,?,?) ON CONFLICT(rule, machine) DO UPDATE SET "
        "reason = excluded.reason, last_day = excluded.last_day, made = excluded.made, made_by = excluded.made_by",
        { e.rule, e.machine, e.reason, e.until, e.at, e.by });
}

bool ExceptionStore::remove(const std::string& rule, const std::string& machine) const
{
    const bool was = all().contains({ rule, machine });
    return m_db.execute("DELETE FROM rule_exceptions WHERE rule = ? AND machine = ?", { rule, machine }) && was;
}

std::vector<updraft::fleet::RuleException> ExceptionStore::takeEnded(TimePoint now) const
{
    std::vector<RuleException> out;

    for (const auto& [key, e] : all())
    {
        if (!e.inForce(now) && remove(key.first, key.second))
        {
            out.push_back(e);
        }
    }

    return out;
}

bool ExceptionStore::dropChanged(const std::vector<ComplianceRule>& before,
                                 const std::vector<ComplianceRule>& after) const
{
    for (const ComplianceRule& old : before)
    {
        const auto now = std::find_if(after.begin(), after.end(),
                                      [&](const ComplianceRule& r)
                                      {
                                          return r.id == old.id;
                                      });
        if (now != after.end() && RuleException::sameTest(old, *now))
        {
            continue;
        }

        if (!m_db.execute("DELETE FROM rule_exceptions WHERE rule = ?", { old.id }))
        {
            return false;
        }
    }

    return true;
}
