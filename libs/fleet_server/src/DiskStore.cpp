#include "DiskStore.h"

#include "FleetFields.h"

using updraft::DiskReport;
using updraft::base::Json;

bool DiskStore::createTables() const
{
    return m_db.execute(
        "CREATE TABLE IF NOT EXISTS machine_disks (machine TEXT PRIMARY KEY, received TEXT NOT NULL, report TEXT NOT NULL)");
}

bool DiskStore::store(const Json& entry, const std::string& now) const
{
    const std::string& machine = entry["machine"].asString();

    if (!FleetFields::machineId(machine))
    {
        return false;
    }

    if (entry["report"].isNull())
    {
        return m_db.execute("DELETE FROM machine_disks WHERE machine = ?", { machine });
    }

    const auto report = DiskReport::read(entry["report"]);

    return report &&
           m_db.execute(
               "INSERT INTO machine_disks(machine, received, report) VALUES (?,?,?) ON CONFLICT(machine) DO UPDATE SET received = excluded.received, report = excluded.report",
               { machine, now, report->toJson().dump() });
}

std::map<std::string, DiskReport> DiskStore::all(const std::string& only) const
{
    std::map<std::string, DiskReport> out;

    const auto rows = only.empty()
                          ? m_db.query("SELECT machine, report FROM machine_disks")
                          : m_db.query("SELECT machine, report FROM machine_disks WHERE machine = ?", { only });
    for (const updraft::db::Row& row : rows ? *rows : updraft::db::Rows{})
    {
        const auto parsed = Json::parse(row.text(1));
        auto report = parsed ? DiskReport::read(*parsed) : std::nullopt;
        if (report)
        {
            out.emplace(row.text(0), std::move(*report));
        }
    }

    return out;
}
