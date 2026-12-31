// +--------------------------------------------------------------------------------------------------+
// | File:        RestartCommand.h                                                                    |
// | Description: A restart: planned, never at once, because whoever is at the machine is warned      |
// |              first.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandHandler.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::agent
{

class RestartKeeper;

// A restart: planned, never at once, because whoever is at the machine is warned first. The last result comes after
// the machine has started again.
class RestartCommand : public CommandHandler
{
public:
    explicit RestartCommand(const std::unique_ptr<RestartKeeper>& restarts)
        : m_restarts(restarts)
    {}

    std::vector<fleet::CommandAction> actions() const override { return { fleet::CommandAction::Restart }; }

    CommandResult run(const CommandOrder& order) override;

private:
    std::string plan(const CommandOrder& order);

    const std::unique_ptr<RestartKeeper>& m_restarts;
};

} // namespace updraft::agent
