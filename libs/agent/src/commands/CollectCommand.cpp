#include "CollectCommand.h"

#include "updraft/agent/BundleRunner.h"
#include "updraft/agent/Voice.h"

namespace updraft::agent
{

CommandResult CollectCommand::run(const CommandOrder& order)
{
    const fleet::Command& command = order.command;
    const std::string why =
        m_bundles ? m_bundles->start(command.id, command.collect, order.by.keys()) : std::string("collect-off");

    if (why.empty())
    {
        m_voice.record("info", "command " + command.id + ": collecting " + command.collect.describe() + " for " +
                                   order.by.describe());
    }

    return CommandResult::unless(why, "started");
}

} // namespace updraft::agent
