#include "AccountCommand.h"

#include "updraft/agent/Voice.h"
#include "updraft/machine_care/AdminTerms.h"

namespace updraft::agent
{

CommandResult AccountCommand::run(const CommandOrder& order)
{
    if (!m_config.accountsEnabled)
    {
        return CommandResult::refused("accounts-off");
    }

    const fleet::Command& command = order.command;
    const fleet::AccountChange& change = command.localAccount;
    const std::string why =
        change.forATime()
            ? m_terms->give({ change.name, *change.minutes, "command", order.by.describe(), {} }, command.id)
            : m_terms->change(command.id, change);

    m_voice.record(why.empty() ? "info" : "warn", "command " + command.id + ": " + change.describe() + ", asked by " +
                                                      order.by.describe() + (why.empty() ? "" : " (" + why + ")"));
    return CommandResult::unless(why, "started");
}

} // namespace updraft::agent
