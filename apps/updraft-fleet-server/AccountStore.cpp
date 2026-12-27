#include "AccountStore.h"

#include "FleetFields.h"

using updraft::AccountReport;
using updraft::base::Json;

bool AccountStore::createTables() const
{
    return m_db.execute(
        "CREATE TABLE IF NOT EXISTS machine_accounts (machine TEXT PRIMARY KEY, received TEXT NOT NULL, report TEXT NOT NULL)");
}

bool AccountStore::store(const Json& entry, const std::string& now) const
{
    const std::string& machine = entry["machine"].asString();

    if (!FleetFields::machineId(machine))
    {
        return false;
    }

    if (entry["report"].isNull())
    {
        return m_db.execute("DELETE FROM machine_accounts WHERE machine = ?", { machine });
    }

    const auto report = AccountReport::read(entry["report"]);
    return report &&
           m_db.execute(
               "INSERT INTO machine_accounts(machine, received, report) VALUES (?,?,?) ON CONFLICT(machine) DO UPDATE SET received = excluded.received, report = excluded.report",
               { machine, now, report->toJson().dump() });
}

std::map<std::string, AccountReport> AccountStore::all(const std::string& only) const
{
    std::map<std::string, AccountReport> out;

    const auto rows = only.empty()
                          ? m_db.query("SELECT machine, report FROM machine_accounts")
                          : m_db.query("SELECT machine, report FROM machine_accounts WHERE machine = ?", { only });
    for (const updraft::db::Row& q : rows ? *rows : updraft::db::Rows{})
    {
        if (const auto parsed = Json::parse(q.text(1)))
        {
            if (auto report = AccountReport::read(*parsed))
            {
                out.emplace(q.text(0), std::move(*report));
            }
        }
    }

    return out;
}
