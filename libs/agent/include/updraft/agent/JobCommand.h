// +--------------------------------------------------------------------------------------------------+
// | File:        JobCommand.h                                                                        |
// | Description: Stops, pauses or resumes the work of an earlier command.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandHandler.h"
#include "updraft/agent/Export.h"
#include "updraft/agent/WorkControl.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::agent
{

// Stops, pauses or resumes the work of an earlier command.
class UPDRAFT_AGENT_EXPORT JobCommand : public CommandHandler
{
public:
    explicit JobCommand(WorkControl& work)
        : m_work(work)
    {}

    std::vector<fleet::CommandAction> actions() const override { return { fleet::CommandAction::Job }; }

    CommandResult run(const CommandOrder& order) override;

private:
    WorkControl& m_work;
};

} // namespace updraft::agent
