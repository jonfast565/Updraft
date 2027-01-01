#include "OneStepTask.h"

#include "updraft/files/Names.h"

namespace updraft::files
{

std::string OneStepTask::rename() const
{
    const std::string& path = m_op.paths.front();
    const std::string next = Names::join(Names::folderOf(path), m_op.to);

    if (const std::string why = m_around.reach.refusal(path, Reach::Use::Uproot); !why.empty())
    {
        return why;
    }

    const std::string why = m_around.reach.refusal(next, Reach::Use::Write);

    return why.empty() ? m_around.disk.rename(path, next) : why;
}

Task::Turn OneStepTask::step()
{
    const std::string& path = m_op.paths.front();

    m_progress.counted = true;
    m_progress.ofItems = 1;

    std::string why;

    if (m_op.kind == Operation::Kind::Rename)
    {
        why = rename();
    }
    else if (why = m_around.reach.refusal(path, Reach::Use::Write); why.empty())
    {
        why = m_around.disk.makeFolder(path);
    }

    m_progress.items = why.empty() ? 1 : 0;
    return end(why, path);
}

} // namespace updraft::files
