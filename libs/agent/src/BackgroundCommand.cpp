#include "updraft/agent/BackgroundCommand.h"

namespace updraft::agent
{

CommandResult BackgroundCommand::run(const CommandOrder& order)
{
    if (const std::string why = refusal(order); !why.empty())
    {
        return CommandResult::refused(why);
    }

    if (!start(order))
    {
        return { "failed", "start" };
    }

    return CommandResult::applied(waits(order.command.id) ? "queued" : "started");
}

} // namespace updraft::agent
