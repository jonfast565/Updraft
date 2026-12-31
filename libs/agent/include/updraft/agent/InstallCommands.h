// +--------------------------------------------------------------------------------------------------+
// | File:        InstallCommands.h                                                                   |
// | Description: Install, roll back and remove a product.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandHandler.h"
#include "updraft/agent/CommandHost.h"
#include "updraft/agent/Export.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::agent
{

// Install, roll back and remove a product.
class UPDRAFT_AGENT_EXPORT InstallCommands : public CommandHandler
{
public:
    explicit InstallCommands(CommandHost& host)
        : m_host(host)
    {}

    std::vector<fleet::CommandAction> actions() const override
    {
        return { fleet::CommandAction::Install, fleet::CommandAction::Rollback, fleet::CommandAction::Uninstall };
    }

    CommandResult run(const CommandOrder& order) override;

private:
    CommandResult install(const CommandOrder& order);
    CommandResult rollback(const fleet::Command& command);
    CommandResult uninstall(const fleet::Command& command);

    CommandHost& m_host;
};

} // namespace updraft::agent
