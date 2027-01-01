#include "CopyTask.h"

#include "updraft/files/Names.h"

#include <algorithm>

namespace updraft::files
{

namespace
{

constexpr std::size_t kStep = 1024 * 1024;

} // namespace

CopyTask::CopyTask(Around around, Operation operation, bool again)
    : Task(around, std::move(operation)),
      m_again(again),
      m_phase(moving() ? Phase::Rename : Phase::Count),
      m_walk(m_around.disk, m_around.reach, m_op.paths, moving() ? Reach::Use::Uproot : Reach::Use::Look, Item::kMost)
{}

Task::Turn CopyTask::step()
{
    switch (m_phase)
    {
    case Phase::Rename:
        return rename();
    case Phase::Count:
        return count();
    case Phase::Copy:
        return copy();
    default:
        return clear();
    }
}

// All of them or none: some renamed and some not would leave it to chance what a second try finds.
Task::Turn CopyTask::rename()
{
    const Reach& reach = m_around.reach;
    Entry to;

    if (const std::string why = m_around.disk.look(m_op.to, &to); !why.empty())
    {
        return end(why, m_op.to);
    }

    for (const std::string& path : m_op.paths)
    {
        const std::string next = Names::join(m_op.to, Names::last(path));
        std::string why = reach.refusal(path, Reach::Use::Uproot);

        why = why.empty() ? reach.refusal(next, Reach::Use::Write) : why;
        why = why.empty() && Names::holds(path, m_op.to) ? "into-itself" : why;

        if (!why.empty())
        {
            return end(why, path);
        }

        Entry e;
        Entry there;
        const bool onItsVolume = m_around.disk.look(path, &e).empty() && e.id.volume == to.id.volume;

        if (!onItsVolume || m_around.disk.look(next, &there).empty())
        {
            m_phase = Phase::Count;
            return Turn::More;
        }
    }

    m_progress.counted = true;
    m_progress.ofItems = m_op.paths.size();

    for (const std::string& path : m_op.paths)
    {
        const std::string why = m_around.disk.rename(path, Names::join(m_op.to, Names::last(path)));

        if (!why.empty())
        {
            failed(why, path);
            continue;
        }

        ++m_progress.items;
    }

    return end();
}

Task::Turn CopyTask::count()
{
    if (m_walk.step())
    {
        return Turn::More;
    }

    if (!m_walk.code().empty())
    {
        return end(m_walk.code(), m_walk.detail());
    }

    for (const std::string& path : m_op.paths)
    {
        if (Names::holds(path, m_op.to))
        {
            return end("into-itself", path);
        }
    }

    if (const std::string why = m_around.reach.refusal(m_op.to, Reach::Use::Write); !why.empty())
    {
        return end(why, m_op.to);
    }

    if (const std::string why = noRoom(m_op.to, m_walk.bytes()); !why.empty())
    {
        return end(why, m_op.to);
    }

    m_progress.counted = true;
    m_progress.ofBytes = m_walk.bytes();
    m_progress.ofItems = m_walk.found().size();
    m_phase = Phase::Copy;
    return Turn::More;
}

// A folder is made, a file is opened. "" with nothing open: it is through.
std::string CopyTask::place(const TreeWalk::Found& one, const std::string& path)
{
    if (one.kind == Entry::Kind::File)
    {
        return begin(one, path);
    }

    if (one.kind != Entry::Kind::Folder)
    {
        ++m_progress.left;
        return {};
    }

    const std::string why = m_around.disk.makeFolder(path);
    const bool inside = one.item.path.find('/') != std::string::npos;

    return why == "exists" && (m_op.replace || m_again || inside) ? "" : why;
}

std::string CopyTask::begin(const TreeWalk::Found& one, const std::string& path)
{
    Entry there;
    Entry from;
    const bool exists = m_around.disk.look(path, &there).empty();

    if (exists && m_around.disk.look(one.path, &from).empty() && from.id.known() && from.id == there.id)
    {
        return "same";
    }

    if (exists && m_again && there.size == one.item.size && there.changed == one.item.changed)
    {
        m_before += one.item.size;
        return {}; // from before the break
    }

    if (exists && !m_op.replace)
    {
        return "exists";
    }

    std::string why;

    m_source = m_around.disk.open(one.path, &why);

    if (!m_source)
    {
        return why;
    }

    m_read = 0;
    m_filling = std::make_unique<Filling>(m_around.disk, path, m_op.number, m_at);
    m_progress.half = m_filling->filled();
    return m_filling->begin(false);
}

void CopyTask::through(const std::string& why)
{
    const auto& one = m_walk.found()[m_at];

    if (!why.empty())
    {
        failed(why, one.path);
    }

    if (!why.empty() && m_filling)
    {
        m_filling->drop();
    }

    m_progress.items += why.empty() ? 1 : 0;
    m_filling.reset();
    m_source.reset();
    m_progress.half.clear();
    ++m_at;
}

bool CopyTask::next()
{
    const auto& one = m_walk.found()[m_at];
    std::string bytes;

    if (!m_source->read(m_read, kStep, &bytes))
    {
        through("failed");
        return false;
    }

    if (bytes.empty())
    {
        const std::string why = m_filling->finish({}, m_op.replace, one.item.changed, one.path);

        m_before += one.item.size;
        through(why);
        return false;
    }

    if (const std::string why = m_filling->add(bytes); !why.empty())
    {
        through(why);
        return false;
    }

    m_read += bytes.size();
    m_progress.bytes = m_before + m_read;
    return true;
}

Task::Turn CopyTask::copy()
{
    if (m_source)
    {
        next();
        return Turn::More;
    }

    if (m_at == m_walk.found().size())
    {
        m_phase = Phase::Clear;
        return moving() && code().empty() && m_progress.left == 0 ? Turn::More
                                                                  : end(moving() && m_progress.left > 0 ? "links-left" : "");
    }

    const TreeWalk::Found& one = m_walk.found()[m_at];

    m_progress.now = one.path;

    const std::string why = place(one, Names::join(m_op.to, one.item.path));

    if (!why.empty() || !m_source)
    {
        through(why);
    }

    return why == "full" ? end() : Turn::More;
}

Task::Turn CopyTask::clear()
{
    auto& found = m_walk.found();

    if (found.empty())
    {
        return end();
    }

    const std::string path = found.back().path;

    found.pop_back();

    if (const std::string why = m_around.disk.remove(path); !why.empty())
    {
        failed(why, path);
    }

    return Turn::More;
}

void CopyTask::drop()
{
    if (m_filling)
    {
        m_filling->drop();
    }
}

} // namespace updraft::files
