// +--------------------------------------------------------------------------------------------------+
// | File:        SessionCommands.h                                                                   |
// | Description: Screen, macro, terminal and tools, live.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandHandler.h"
#include "updraft/agent/Export.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::agent
{

class LiveSessions;

// Screen, macro, terminal and tools, live. The last result comes when the session ends.
class UPDRAFT_AGENT_EXPORT SessionCommands : public CommandHandler
{
public:
    explicit SessionCommands(const std::unique_ptr<LiveSessions>& sessions)
        : m_sessions(sessions)
    {}

    std::vector<fleet::CommandAction> actions() const override
    {
        return
        {
            fleet::CommandAction::Desktop, fleet::CommandAction::Macro, fleet::CommandAction::Terminal,
            fleet::CommandAction::Manage, fleet::CommandAction::Files
        };
    }

    CommandResult run(const CommandOrder& order) override;

private:
    std::string start(const CommandOrder& order);

    const std::unique_ptr<LiveSessions>& m_sessions;
};

} // namespace updraft::agent
