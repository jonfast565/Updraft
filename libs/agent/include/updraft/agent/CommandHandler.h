// +--------------------------------------------------------------------------------------------------+
// | File:        CommandHandler.h                                                                    |
// | Description: Obeys some kinds of commands.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandOrder.h"
#include "updraft/agent/CommandResult.h"
#include "updraft/agent/Export.h"
#include "updraft/fleet/CommandAction.h"

#include <vector>

namespace updraft::agent
{

// Obeys some kinds of commands. By the time it is asked the command has been verified (signature, account, right,
// expiry, serial, target); whether this machine's owner allows it is the handler's to say.
class UPDRAFT_AGENT_EXPORT CommandHandler
{
public:
    virtual ~CommandHandler() = default;
    virtual std::vector<fleet::CommandAction> actions() const = 0;
    virtual CommandResult run(const CommandOrder& order) = 0;
};

} // namespace updraft::agent
