#include "WakeCommand.h"

#include "updraft/agent/Voice.h"
#include "updraft/agent/WakeSender.h"

namespace updraft::agent
{

CommandResult WakeCommand::run(const CommandOrder& order)
{
    const fleet::Command& command = order.command;
    const std::string why = m_sender ? m_sender->send(command.wake) : "wake-off";

    m_voice.record(why.empty() ? "info" : "warn", "command " + command.id + ": wake packets for " +
                                                      std::to_string(command.wake.macs.size()) + " address(es) " +
                                                      (why.empty() ? "sent" : "not sent (" + why + ")") +
                                                      ", asked by " + order.by.describe());

    if (why.empty() || why == "wake-off" || why == "busy")
    {
        return CommandResult::unless(why, "sent");
    }

    return { "failed", why };
}

} // namespace updraft::agent
