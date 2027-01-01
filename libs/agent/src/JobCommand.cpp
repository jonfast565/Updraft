#include "updraft/agent/JobCommand.h"

#include "updraft/agent_run/MachineFiles.h"

namespace updraft::agent
{

// "pending" when it takes effect at the work's next safe point: the work's own result says when. A pause ends by itself
// with the command that asked for it (WorkControl caps it).
CommandResult JobCommand::run(const CommandOrder& order)
{
    const fleet::JobControl& job = order.command.job;
    const std::string work =
        job.operation > 0 ? std::string(MachineFiles::kWork) + std::to_string(job.operation) : job.command;
    const WorkAnswer answer = m_work.control(job.op, { work, 0 }, order.command.expires);

    return CommandResult::unless(answer.refusal, answer.pending ? "pending" : "");
}

} // namespace updraft::agent
