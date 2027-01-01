#include "updraft/files/Task.h"

#include "tasks/CopyTask.h"
#include "tasks/DeleteTask.h"
#include "tasks/GetTask.h"
#include "tasks/OneStepTask.h"
#include "tasks/SendTask.h"

namespace updraft::files
{

std::unique_ptr<Task> Task::make(Around around, Operation operation, bool again)
{
    switch (operation.kind)
    {
    case Operation::Kind::Get:
        return std::make_unique<GetTask>(std::move(around), std::move(operation));
    case Operation::Kind::Send:
        return std::make_unique<SendTask>(std::move(around), std::move(operation), again);
    case Operation::Kind::Copy:
    case Operation::Kind::Move:
        return std::make_unique<CopyTask>(std::move(around), std::move(operation), again);
    case Operation::Kind::Delete:
        return std::make_unique<DeleteTask>(std::move(around), std::move(operation));
    default:
        return std::make_unique<OneStepTask>(std::move(around), std::move(operation));
    }
}

Task::Turn Task::run()
{
    const Turn turn = step();

    if (turn == Turn::Done)
    {
        over();
    }

    return turn;
}

void Task::failed(const std::string& code, const std::string& path)
{
    if (m_code.empty())
    {
        m_code = code;
        m_detail = path;
    }
}

Task::Turn Task::end(const std::string& code, const std::string& path)
{
    if (!code.empty())
    {
        failed(code, path);
    }

    m_progress.now.clear();
    return Turn::Done;
}

std::string Task::noRoom(const std::string& folder, std::uint64_t bytes) const
{
    if (m_around.most > 0 && bytes > m_around.most)
    {
        return "size";
    }

    const std::int64_t free = m_around.disk.freeBytes(folder);

    return bytes > 0 && free >= 0 && std::uint64_t(free) < bytes + m_around.disk.reserve() ? "disk" : "";
}

} // namespace updraft::files
