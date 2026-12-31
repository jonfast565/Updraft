#include "updraft/agent/JobCommand.h"

namespace updraft::agent
{

// "pending" when it takes effect at the work's next safe point: the work's own result says when. A pause ends by itself
// with the command that asked for it (WorkControl caps it).
CommandResult JobCommand::run(const CommandOrder& order)
{
    const fleet::JobControl& job = order.command.job;
    const WorkAnswer answer = m_work.control(job.op, { job.command, 0 }, order.command.expires);

    return CommandResult::unless(answer.refusal, answer.pending ? "pending" : "");
}

} // namespace updraft::agent
