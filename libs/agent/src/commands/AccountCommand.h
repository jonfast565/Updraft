// +--------------------------------------------------------------------------------------------------+
// | File:        AccountCommand.h                                                                    |
// | Description: An account of this machine to change.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandHandler.h"
#include "updraft/agent_config/AgentConfig.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::agent
{

class AdminTerms;
class Voice;

// An account of this machine to change. The last result comes when it was looked at, changed and looked at again.
class AccountCommand : public CommandHandler
{
public:
    AccountCommand(const AgentConfig& config, const std::unique_ptr<AdminTerms>& terms, Voice& voice)
        : m_config(config),
          m_terms(terms),
          m_voice(voice)
    {}

    std::vector<fleet::CommandAction> actions() const override { return { fleet::CommandAction::LocalAccount }; }

    CommandResult run(const CommandOrder& order) override;

private:
    const AgentConfig& m_config;
    const std::unique_ptr<AdminTerms>& m_terms;
    Voice& m_voice;
};

} // namespace updraft::agent
