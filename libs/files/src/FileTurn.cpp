#include "updraft/files/FileTurn.h"

namespace updraft::files
{

using State = FileBook::State;
using Wanted = FileBook::Wanted;

FileTurn::FileTurn(Surroundings around, Clock clock)
    : m_around(std::move(around)),
      m_clock(std::move(clock))
{}

bool FileTurn::pick(FileBook* book, bool smallOnly)
{
    const FileBook::Row* row = book->next(smallOnly, m_clock());

    if (!row)
    {
        return false;
    }

    m_op = row->op;
    m_again = row->begun;
    m_wanted = Wanted::Go;
    m_turn = Task::Turn::More;
    m_dropped = false;
    return true;
}

void FileTurn::work()
{
    if (m_wanted == Wanted::Remove)
    {
        if (m_task)
        {
            m_task->drop();
        }

        m_dropped = true;
        return;
    }

    if (m_wanted == Wanted::Pause)
    {
        return;
    }

    if (!m_task)
    {
        m_task = Task::make(m_around(m_op), m_op, m_again);
    }

    m_turn = m_task->run();
}

bool FileTurn::settle(FileBook* book)
{
    const auto now = m_clock();

    if (m_task)
    {
        book->progress(m_op.number, m_task->progress(), now);
    }

    if (m_dropped || m_wanted == Wanted::Pause)
    {
        book->ended(m_op.number, m_dropped ? State::Removed : State::Paused, {}, {}, now);
        m_task.reset();
        return false;
    }

    if (m_turn == Task::Turn::Done)
    {
        const std::string code = m_task->code();

        book->ended(m_op.number, code.empty() ? State::Done : State::Failed, code, m_task->detail(), now);
        m_task.reset();
        return false;
    }

    m_wanted = book->wanted(m_op.number);

    // stopped or paused during this step: the next one sees to it, or it would begin again once the other side is back
    if (m_turn == Task::Turn::Away && m_wanted == Wanted::Go)
    {
        book->ended(m_op.number, State::Away, {}, {}, now);
        m_task.reset();
        return false;
    }

    return true;
}

} // namespace updraft::files
