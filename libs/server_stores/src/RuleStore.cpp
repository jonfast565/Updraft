#include "RuleStore.h"

#include "ExceptionStore.h"

#include "updraft/db/Transaction.h"
#include "updraft/rule_lang/RuleParser.h"

#include <algorithm>
#include <set>

using namespace updraft::fleet;
using Json = updraft::base::Json;

std::vector<ComplianceRule> RuleStore::all() const
{
    std::vector<ComplianceRule> out;

    const auto rows = m_db.query("SELECT json FROM rules ORDER BY position");
    for (const updraft::db::Row& row : rows ? *rows : updraft::db::Rows{})
    {
        const auto parsed = Json::parse(row.text(0));
        const auto rule = parsed ? RuleParser::fromJson(*parsed) : std::nullopt;
        if (rule)
        {
            out.push_back(*rule);
        }
    }

    return out;
}

Json RuleStore::asJson() const
{
    Json out
    {
        Json::Array{}
    };

    for (const ComplianceRule& r : all())
    {
        out.push(RuleParser::toJson(r));
    }

    Json result;

    result.set("rules", std::move(out));
    return result;
}

bool RuleStore::refuse(std::string* why, const std::string& reason)
{
    if (why)
    {
        *why = reason;
    }

    return false;
}

bool RuleStore::set(const Json& rules, std::string* why) const
{
    if (rules.size() > std::size_t(kMaxRules))
    {
        return refuse(why, "at most " + std::to_string(kMaxRules) + " rules");
    }

    std::vector<ComplianceRule> parsed;

    std::set<std::string> seen;
    for (const Json& entry : rules.array())
    {
        std::string reason;
        const auto rule = RuleParser::fromJson(entry, &reason);

        if (!rule || seen.count(rule->id))
        {
            return refuse(why, rule ? "duplicate rule id " + rule->id : reason);
        }

        seen.insert(rule->id);
        parsed.push_back(*rule);
    }

    const auto before = all();
    updraft::db::Transaction tx(m_db);

    if (!tx.started() || !ExceptionStore(m_db).dropChanged(before, parsed) || !m_db.execute("DELETE FROM rules"))
    {
        return false;
    }

    std::int64_t position = 0;
    for (const ComplianceRule& rule : parsed)
    {
        if (!m_db.execute("INSERT INTO rules(id, position, json) VALUES (?,?,?)",
                          { rule.id, position++, RuleParser::toJson(rule).dump() }))
        {
            return false;
        }
    }

    return tx.commit();
}

bool RuleStore::has(const std::string& id) const
{
    const auto rows = m_db.query("SELECT 1 FROM rules WHERE id = ?", { id });

    return rows && !rows->empty();
}
