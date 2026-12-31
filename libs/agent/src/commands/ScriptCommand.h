// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptCommand.h                                                                     |
// | Description: A script to run now, or at times of its own.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/BackgroundCommand.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::agent
{

class ScriptThread;
class TaskRunner;

// A script to run now, or at times of its own.
class ScriptCommand : public BackgroundCommand
{
public:
    ScriptCommand(const std::unique_ptr<ScriptThread>& scripts, const std::unique_ptr<TaskRunner>& tasks)
        : m_scripts(scripts),
          m_tasks(tasks)
    {}

    std::vector<fleet::CommandAction> actions() const override { return { fleet::CommandAction::RunScript }; }

    CommandResult run(const CommandOrder& order) override;

private:
    std::string refusal(const CommandOrder& order) const override;
    bool start(const CommandOrder& order) override;
    std::string schedule(const CommandOrder& order) const; // scripts-off, interpreter or too-many, "" = it is planned

    const std::unique_ptr<ScriptThread>& m_scripts;
    const std::unique_ptr<TaskRunner>& m_tasks;
};

} // namespace updraft::agent
