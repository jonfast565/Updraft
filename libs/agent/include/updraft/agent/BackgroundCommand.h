// +--------------------------------------------------------------------------------------------------+
// | File:        BackgroundCommand.h                                                                 |
// | Description: A command whose work goes on in the background: its first result says that it       |
// |              started, or waits behind others.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandHandler.h"
#include "updraft/agent/Export.h"

#include <string>

namespace updraft::agent
{

// A command whose work goes on in the background: its first result says that it started, or waits behind others.
class UPDRAFT_AGENT_EXPORT BackgroundCommand : public CommandHandler
{
public:
    CommandResult run(const CommandOrder& order) override;

private:
    virtual std::string refusal(const CommandOrder& order) const = 0; // a short code, "" = it may start now
    virtual bool start(const CommandOrder& order) = 0;

    virtual bool waits(const std::string& /*command*/) const { return false; } // behind another one
};

} // namespace updraft::agent
