// +--------------------------------------------------------------------------------------------------+
// | File:        MessageCommand.h                                                                    |
// | Description: A message for whoever is at the machine.                                            |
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

class MessageKeeper;

// A message for whoever is at the machine. The last result comes when it was shown, or its time is over.
class MessageCommand : public CommandHandler
{
public:
    explicit MessageCommand(const std::unique_ptr<MessageKeeper>& messages)
        : m_messages(messages)
    {}

    std::vector<fleet::CommandAction> actions() const override { return { fleet::CommandAction::Message }; }

    CommandResult run(const CommandOrder& order) override;

private:
    const std::unique_ptr<MessageKeeper>& m_messages;
};

} // namespace updraft::agent
