#include "updraft/agent/TaskRunner.h"

namespace updraft::agent
{

using fleet::ScheduledTask;
using fleet::TaskBook;

TaskRunner::TaskRunner(io::Scheduler& scheduler, std::string machine, Host host)
    : m_machine(std::move(machine)),
      m_host(std::move(host)),
      m_timer(scheduler)
{
    m_timer.setRepeating(true);

    const auto callback = [this]
    {
        look();
    };

    m_timer.setCallback(callback);
}

// A damaged record is left as it is: the next task replaces it, and until then somebody can look at it.
void TaskRunner::resume(const std::string& state)
{
    if (!m_book.restore(state))
    {
        return m_host.log("error",
                          "the record of scheduled scripts is damaged: none of them runs until it is scheduled again");
    }

    if (!m_book.all().empty())
    {
        m_timer.start(kLook);
    }
}

std::string TaskRunner::add(const fleet::Command& opened, const fleet::ApprovedBy& by)
{
    if (const std::string why = m_book.add(opened, by); !why.empty())
    {
        return why;
    }

    store();
    m_timer.start(kLook);
    return {};
}

bool TaskRunner::stop(const std::string& id)
{
    if (!holds(id))
    {
        return false;
    }

    end(id, "applied", "task-stopped");
    return true;
}

bool TaskRunner::pause(const std::string& id, bool paused)
{
    if (!m_book.setPaused(id, paused))
    {
        return false;
    }

    store();
    m_host.result(id, "applied", paused ? "task-paused" : "scheduled");
    return true;
}

void TaskRunner::look()
{
    const base::TimePoint now = m_host.now();

    if (const ScheduledTask* task = m_book.due(now))
    {
        run(ScheduledTask(*task));
    }

    const auto over = m_book.takeOver(now);

    if (!over.empty())
    {
        store();
    }

    for (const ScheduledTask& t : over)
    {
        m_host.result(t.id, t.last ? "applied" : "failed", t.last ? "task-ended" : "task-missed");
    }

    if (m_book.all().empty())
    {
        m_timer.stop();
    }
}

// The slot is written down as used before anything starts: an agent that stops in the middle does not run it a second
// time.
void TaskRunner::run(const ScheduledTask& task)
{
    const base::TimePoint now = m_host.now();
    fleet::ApprovedBy by;
    const TaskBook::Standing standing = TaskBook::standing(task, m_host.trust(), m_machine, now, &by);

    if (standing == TaskBook::Standing::Ended)
    {
        return end(task.id, "refused", "not-allowed");
    }

    const std::string why = standing == TaskBook::Standing::Wait ? "certificate-ended" : m_host.refusal(task.script);

    if (why == "busy")
    {
        return;
    }

    fleet::Command command;
    command.action = fleet::CommandAction::RunScript;
    command.script = task.script;
    command.id = m_book.begin(task.id, *task.due(now));

    store();

    if (!why.empty())
    {
        return m_host.result(command.id, "refused", why);
    }

    m_host.log("info", "scheduled script \"" + task.schedule.name + "\" (" + task.id + ") starts, approved by " +
                           by.describe());
    m_host.start(command, by) ? m_host.result(command.id, "applied", "started")
                              : m_host.result(command.id, "failed", "start");
}

void TaskRunner::store()
{
    m_host.save(m_book.dump());
}

void TaskRunner::end(const std::string& id, const std::string& outcome, const std::string& code)
{
    m_book.remove(id);
    store();
    m_host.log(outcome == "refused" ? "warn" : "info", "scheduled script " + id + " ends (" + code + ")");
    m_host.result(id, outcome, code);
}

} // namespace updraft::agent
