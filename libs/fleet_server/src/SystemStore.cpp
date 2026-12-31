#include "SystemStore.h"

#include "FleetFields.h"

using updraft::SystemReport;
using updraft::base::Json;

bool SystemStore::createTables() const
{
    return m_db.execute(
        "CREATE TABLE IF NOT EXISTS machine_system (machine TEXT PRIMARY KEY, received TEXT NOT NULL, report TEXT NOT NULL)");
}

bool SystemStore::store(const Json& entry, const std::string& now) const
{
    const std::string& machine = entry["machine"].asString();

    if (!FleetFields::machineId(machine))
    {
        return false;
    }

    if (entry["report"].isNull())
    {
        return m_db.execute("DELETE FROM machine_system WHERE machine = ?", { machine });
    }

    auto report = SystemReport::read(entry["report"]);

    if (!report)
    {
        return false;
    }

    report->events.clear();
    return m_db.execute(
        "INSERT INTO machine_system(machine, received, report) VALUES (?,?,?) ON CONFLICT(machine) DO UPDATE SET received = excluded.received, report = excluded.report",
        { machine, now, report->toJson().dump() });
}

std::map<std::string, SystemReport> SystemStore::all(const std::string& only) const
{
    std::map<std::string, SystemReport> out;

    const auto rows = only.empty()
                          ? m_db.query("SELECT machine, report FROM machine_system")
                          : m_db.query("SELECT machine, report FROM machine_system WHERE machine = ?", { only });
    for (const updraft::db::Row& row : rows ? *rows : updraft::db::Rows{})
    {
        const auto parsed = Json::parse(row.text(1));
        auto report = parsed ? SystemReport::read(*parsed) : std::nullopt;
        if (report)
        {
            out.emplace(row.text(0), std::move(*report));
        }
    }

    return out;
}
