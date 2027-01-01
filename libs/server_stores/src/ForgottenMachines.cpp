#include "ForgottenMachines.h"

#include "updraft/db/Transaction.h"

using updraft::base::Time;

bool ForgottenMachines::createTables() const
{
    return m_db.execute(
        "CREATE TABLE IF NOT EXISTS forgotten_machines (machine TEXT PRIMARY KEY, forgotten TEXT NOT NULL)");
}

bool ForgottenMachines::forget(const std::string& machine, updraft::base::TimePoint now) const
{
    updraft::db::Transaction tx(m_db);

    if (!tx.started())
    {
        return false;
    }

    for (const char* table :
         {
             "machine_telemetry", "telemetry_history", "machine_state", "machine_names", "machine_details",
             "machine_trust", "machine_wake", "machine_disks", "machine_system", "machine_lacks", "help_requests",
             "machine_accounts", "machine_admin_terms", "machine_known", "machine_changes", "machine_software",
             "software_requests", "software_declined", "assignment_machines", "machine_about", "enrolled_machines",
             "settings_files", "settings_seen", "rule_exceptions", "alerts", "alert_silences", "machine_lines",
             "machine_files", "file_progress"
         })
    {
        if (!m_db.execute(std::string("DELETE FROM ") + table + " WHERE machine = ?", { machine }))
        {
            return false;
        }
    }

    if (!m_db.execute(
            "INSERT INTO forgotten_machines(machine, forgotten) VALUES (?,?) ON CONFLICT(machine) DO UPDATE SET forgotten = excluded.forgotten",
            { machine, Time::toIso(now) }))
    {
        return false;
    }

    return tx.commit();
}

void ForgottenMachines::seen(const std::set<std::string>& machines) const
{
    for (const std::string& m : machines)
    {
        m_db.execute("DELETE FROM forgotten_machines WHERE machine = ?", { m });
    }
}
