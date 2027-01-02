#include "FileJobCommand.h"

#include "updraft/agent/TrustKeeper.h"

namespace updraft::agent
{

std::string FileJobCommand::refusal(const fleet::Command& c) const
{
    if (!m_files || !m_jobs)
    {
        return "files-off";
    }

    if (!c.fileJob.op.changes())
    {
        return {};
    }

    if (!m_files->config().change)
    {
        return "files-change-off";
    }

    // whoever writes files can do alone what is wanted from two
    const auto& file = m_trust.trust().file();

    return file && !file->twoPersonActions.empty() && !c.needsTwo ? "cosign" : "";
}

CommandResult FileJobCommand::run(const CommandOrder& order)
{
    std::string why = refusal(order.command);

    if (why.empty())
    {
        why = m_jobs->add(order.command, order.by.describe(), m_trust.trust());
    }

    return CommandResult::unless(why, m_jobs && m_jobs->waits(order.command.id) ? "queued" : "started");
}

} // namespace updraft::agent
