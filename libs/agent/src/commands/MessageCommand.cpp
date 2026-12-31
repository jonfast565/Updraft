#include "MessageCommand.h"

#include "updraft/agent/MessageKeeper.h"

namespace updraft::agent
{

CommandResult MessageCommand::run(const CommandOrder& order)
{
    const fleet::Command& command = order.command;
    const std::string why = m_messages
                                ? m_messages->add(command.id, order.by.describe(), command.message, command.expires)
                                : "messages-off";

    return CommandResult::unless(why, "queued");
}

} // namespace updraft::agent
