#include "ScriptCommand.h"

#include "updraft/agent/ScriptThread.h"
#include "updraft/agent/TaskRunner.h"

namespace updraft::agent
{

// With a schedule nothing runs now: every run gets an id and results of its own (fleet::TaskRun).
CommandResult ScriptCommand::run(const CommandOrder& order)
{
    return order.command.schedule ? CommandResult::unless(schedule(order), "scheduled") : BackgroundCommand::run(order);
}

std::string ScriptCommand::schedule(const CommandOrder& order) const
{
    const std::string why = refusal(order);
    if (!why.empty() && why != "busy")
    {
        return why;
    }

    return m_tasks ? m_tasks->add(order.command, order.by) : "start";
}

std::string ScriptCommand::refusal(const CommandOrder& order) const
{
    return m_scripts ? m_scripts->refusal(order.command.script) : "scripts-off";
}

bool ScriptCommand::start(const CommandOrder& order)
{
    return m_scripts->start(order.command, order.by);
}

} // namespace updraft::agent
