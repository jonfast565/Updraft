#include "DeleteTask.h"

namespace updraft::files
{

DeleteTask::DeleteTask(Around around, Operation operation)
    : Task(std::move(around), std::move(operation)),
      m_walk(m_around.disk, m_around.reach, m_op.paths, Reach::Use::Uproot, kMost)
{}

Task::Turn DeleteTask::step()
{
    auto& found = m_walk.found();

    if (!m_progress.counted)
    {
        if (m_walk.step())
        {
            m_progress.ofItems = found.size();
            return Turn::More;
        }

        if (!m_walk.code().empty())
        {
            return end(m_walk.code(), m_walk.detail());
        }

        m_progress.counted = true;
        m_progress.ofItems = found.size();
    }

    for (int i = 0; i < kAtOnce && !found.empty(); ++i)
    {
        const TreeWalk::Found one = std::move(found.back());

        found.pop_back();
        m_progress.now = one.path;

        const std::string why = m_around.disk.remove(one.path);
        if (why.empty() || why == "gone")
        {
            ++m_progress.items;
        }
        else
        {
            failed(why, one.path);
        }
    }

    return found.empty() ? end() : Turn::More;
}

} // namespace updraft::files
