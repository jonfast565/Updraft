#include "StartRepair.h"

#include "updraft/agent/Voice.h"

#include "updraft/agent/MachineCopy.h"
#include "updraft/agent_install/Removal.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/state/JobRecord.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/RollbackReport.h"
#include "updraft/uds/StateJournalSink.h"

#include <algorithm>

namespace updraft::agent
{

void StartRepair::interruptedJobs()
{
    for (const JobRecord& j : m_db.jobsInState("running"))
    {
        if (j.kind == "uninstall")
        {
            const bool gone = !m_db.product(j.product); // it was final, and only the job's last line is missing
            const Removal::Result result =
                gone ? Removal::Result{ true, false, {}, {} } : Removal::recover(m_db, j, m_config.stateDir);

            m_db.updateJob(j.id,
                           gone                ? "succeeded"
                           : result.rolledBack ? "rolledback"
                                               : "failed",
                           "recovered", 0, result.error);
            m_voice.record(gone ? "info" : "warn", j.product,
                           gone ? "it was removed" : "removing it was " + result.error);
            continue;
        }

        const std::string backup = uds::Journal::backupDirFor(m_config.stateDir, j.id);
        const uds::RollbackReport rep = uds::recoverJob(&m_db, j.id, backup);

        m_db.updateJob(j.id, rep.ok ? "rolledback" : "failed", "recovered", 0,
                       rep.ok ? "interrupted by a restart; changes were rolled back"
                              : base::Text::join(rep.warnings, "; "));

        if (rep.ok)
        {
            m_db.clearJournal(j.id);
            base::Fs::removeTree(backup);
        }

        m_voice.record(
            rep.ok ? "warn" : "error", j.product,
            "job " + std::to_string(j.id) + " (" + j.fromVer + " -> " + j.toVer + ") was interrupted; " +
                (rep.ok ? std::string("rolled back") : "rollback incomplete: " + base::Text::join(rep.warnings, ";")));
    }
}

// This machine is a copy of a VM. What the original's fleet had asked it to do is the original's, and so are the
// reports it had not sent. An installation that was cut short is not: its files were copied too, so it is recovered
// here. The numbers of the commands it has seen stay as well, so that the copy does not run once more what the original
// ran before.
void StartRepair::originalsWork()
{
    for (const char* key :
         {
             "fetch.queue", "fetch.active", "netboot.plan", "packages.queue", "restart.plan", "scripts.tasks",
             "messages.waiting", "collect.running", "vms.running", "self_service.advice", "self_service.requests",
             "software.report.sig", "state.report.sig", "terms.report.sig", "trust.report.sig", "wake.report.sig"
         })
    {
        m_db.setSetting(key, {});
    }

    std::vector<std::int64_t> ids;

    for (const auto& [id, body] : m_db.pendingReports(m_db.pendingReportCount()))
    {
        ids.push_back(id);
    }

    if (!m_db.dropReports(ids))
    {
        return; // once more at the next start
    }

    MachineCopy::oldWorkGone(m_config.stateDir);
    m_voice.log(
        "warn", {},
        "this virtual machine is a copy of another: it is a new machine and has to join its fleet by itself (updraftd enroll)");
}

void StartRepair::productRecords()
{
    for (const ProductConfig& configured : m_config.products)
    {
        if (m_db.product(configured.name))
        {
            continue;
        }

        ProductRecord record;
        record.name = configured.name;
        record.channel = configured.channel;
        record.installDir = configured.installDir;

        m_db.upsertProduct(record);
    }
}

} // namespace updraft::agent
