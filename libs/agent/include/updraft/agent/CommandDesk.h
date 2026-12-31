// +--------------------------------------------------------------------------------------------------+
// | File:        CommandDesk.h                                                                       |
// | Description: Hands a command that has been verified (signature, expiry, replay, target) to the   |
// |              one handler for it.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandHandler.h"
#include "updraft/agent/CommandOrder.h"
#include "updraft/agent/CommandResult.h"
#include "updraft/agent/Export.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/fleet/VerifiedCommand.h"

#include <map>
#include <memory>
#include <string>

namespace updraft::agent
{

// Hands a command that has been verified (signature, expiry, replay, target) to the one handler for it. Handlers use
// the agent's normal operations: signed policy and manifests, health check and automatic rollback, downgrade rules. A
// command cannot install anything the policy would refuse.
class UPDRAFT_AGENT_EXPORT CommandDesk
{
public:
    void add(std::shared_ptr<CommandHandler> handler); // for all of its actions

    CommandResult run(const CommandOrder& order) const;
    CommandResult runVerified(const fleet::VerifiedCommand& verified, const std::string& envelope = {}) const;

private:
    std::map<fleet::CommandAction, std::shared_ptr<CommandHandler>> m_handlers;
};

} // namespace updraft::agent
