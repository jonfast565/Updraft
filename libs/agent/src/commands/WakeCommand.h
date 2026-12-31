// +--------------------------------------------------------------------------------------------------+
// | File:        WakeCommand.h                                                                       |
// | Description: Wake packets for other machines.                                                    |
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

class Voice;
class WakeSender;

// Wake packets for other machines. "sent" is all there is to say: nothing answers one. The machine shows itself at its
// next report.
class WakeCommand : public CommandHandler
{
public:
    WakeCommand(const std::unique_ptr<WakeSender>& sender, Voice& voice)
        : m_sender(sender),
          m_voice(voice)
    {}

    std::vector<fleet::CommandAction> actions() const override { return { fleet::CommandAction::Wake }; }

    CommandResult run(const CommandOrder& order) override;

private:
    const std::unique_ptr<WakeSender>& m_sender;
    Voice& m_voice;
};

} // namespace updraft::agent
