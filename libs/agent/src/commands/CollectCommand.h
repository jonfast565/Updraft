// +--------------------------------------------------------------------------------------------------+
// | File:        CollectCommand.h                                                                    |
// | Description: Files to collect for the fleet.                                                     |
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

class BundleRunner;
class Voice;

// Files to collect for the fleet.
class CollectCommand : public CommandHandler
{
public:
    CollectCommand(const std::unique_ptr<BundleRunner>& bundles, Voice& voice)
        : m_bundles(bundles),
          m_voice(voice)
    {}

    std::vector<fleet::CommandAction> actions() const override { return { fleet::CommandAction::Collect }; }

    CommandResult run(const CommandOrder& order) override;

private:
    const std::unique_ptr<BundleRunner>& m_bundles;
    Voice& m_voice;
};

} // namespace updraft::agent
