#include "updraft/agent/InstallCommands.h"

#include <algorithm>

namespace updraft::agent
{

CommandResult InstallCommands::run(const CommandOrder& order)
{
    if (order.command.action == fleet::CommandAction::Install)
    {
        return install(order);
    }

    return order.command.action == fleet::CommandAction::Rollback ? rollback(order.command) : uninstall(order.command);
}

CommandResult InstallCommands::install(const CommandOrder& order)
{
    const fleet::Command& command = order.command;

    const std::vector<std::string> names = m_host.productNames();
    if (std::ranges::find(names, command.product) == names.end())
    {
        const std::string why = m_host.offerRefusal(command.product);

        // it may have been published a moment ago
        if (!why.empty() && why != "system-package" && order.mayWait && m_host.installLater(order))
        {
            return CommandResult::applied("started");
        }

        if (!why.empty())
        {
            return CommandResult::refused(why);
        }
    }

    // A manual install never waits for the window; unless the operator said to override it, a held machine refuses
    // instead.
    if (!command.overrideWindow && !m_host.deferralReason().empty())
    {
        return CommandResult::refused("held");
    }

    if (!command.acceptLicense.empty())
    {
        m_host.acceptLicense(command.product, command.acceptLicense);
    }

    return m_host.install(command.product, command.version, command.id) ? CommandResult::applied()
                                                                        : CommandResult{ "failed", "install" };
}

CommandResult InstallCommands::rollback(const fleet::Command& command)
{
    return m_host.rollback(command.product, command.version, command.id) ? CommandResult::applied()
                                                                         : CommandResult{ "failed", "rollback" };
}

CommandResult InstallCommands::uninstall(const fleet::Command& command)
{
    bool later = false;
    const std::string why = m_host.uninstall(command.product, command.id, &later);

    return CommandResult::unless(why, later ? "started" : "");
}

} // namespace updraft::agent
