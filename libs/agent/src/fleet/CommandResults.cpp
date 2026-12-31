#include "CommandResults.h"

#include "updraft/agent/ReportOutbox.h"
#include "updraft/agent_install/InstallDesk.h"

#include "FleetLink.h"
#include "updraft/agent_install/InstallJob.h"
#include "updraft/agent_install/InstallSpec.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Approver.h"

#include <algorithm>

namespace updraft::agent
{

void CommandResults::tell(const std::string& commandId, const std::string& outcome, const std::string& code,
                          const fleet::ApprovedBy& by)
{
    base::Json json;

    json.set("type", "command_result")
        .set("machine", m_link.machine())
        .set("command", commandId)
        .set("outcome", outcome)
        .set("code", code);

    if (!by.approvers.empty())
    {
        // fingerprints only: each console has the trust file with the names
        base::Json keys = base::Json::Array{};

        for (const fleet::Approver& s : by.approvers)
        {
            keys.push(s.fingerprint);
        }

        json.set("signers", std::move(keys));
    }

    // nothing more will follow (a script's final result and an install's log end the command's output themselves)
    if (code != "started" && code != "queued" && code != "paused" && !streamsLog(commandId))
    {
        json.set("final", true);
    }

    m_link.outbox().queue(json.dump());
}

bool CommandResults::streamsLog(const std::string& commandId) const
{
    if (const InstallJob* job = m_installs->job(); job && job->spec.logId == commandId)
    {
        return job->logStream != nullptr;
    }

    if (!m_config.report.installLogs || m_config.report.url.empty())
    {
        return false;
    }

    const auto hasLogId = [&](const InstallSpec& s)
    {
        return s.logId == commandId;
    };

    return std::ranges::any_of(m_installs->queue(), hasLogId);
}

} // namespace updraft::agent
