// +--------------------------------------------------------------------------------------------------+
// | File:        GeneralCommands.h                                                                   |
// | Description: Look for updates now, and pause or resume automatic work.                           |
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

// Look for updates now, and pause or resume automatic work.
class UPDRAFT_AGENT_EXPORT GeneralCommands : public CommandHandler
{
public:
    explicit GeneralCommands(CommandHost& host)
        : m_host(host)
    {}

    std::vector<fleet::CommandAction> actions() const override
    {
        return { fleet::CommandAction::CheckNow, fleet::CommandAction::Pause, fleet::CommandAction::Resume };
    }

    CommandResult run(const CommandOrder& order) override;

private:
    CommandHost& m_host;
};

} // namespace updraft::agent
