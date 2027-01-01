#include "GetTask.h"

#include <algorithm>

namespace updraft::files
{

using Got = Courier::Got;

GetTask::GetTask(Around around, Operation operation)
    : Task(std::move(around), std::move(operation)),
      m_walk(m_around.disk, m_around.reach, m_op.paths, Reach::Use::Look, Item::kMost)
{}

Task::Turn GetTask::step()
{
    if (!m_progress.counted)
    {
        return count();
    }

    return m_offered ? give() : offer();
}

Task::Turn GetTask::count()
{
    if (m_walk.step())
    {
        return Turn::More;
    }

    if (!m_walk.code().empty())
    {
        return end(m_walk.code(), m_walk.detail());
    }

    for (const TreeWalk::Found& one : m_walk.found())
    {
        if (one.kind != Entry::Kind::File && one.kind != Entry::Kind::Folder)
        {
            ++m_progress.left;
            continue;
        }

        m_items.push_back(one.item);
        m_items.back().path += one.kind == Entry::Kind::File ? m_around.disk.wrapping(one.path) : std::string();
        m_paths.push_back(one.path);
    }

    if (m_items.empty())
    {
        return end("special", m_op.paths.front());
    }

    if (m_around.most > 0 && m_walk.bytes() > m_around.most)
    {
        return end("size");
    }

    m_progress.ofBytes = m_walk.bytes();
    m_progress.ofItems = m_items.size();
    m_progress.counted = true;
    return Turn::More;
}

Task::Turn GetTask::offer()
{
    if (!m_outgoing)
    {
        m_outgoing = m_around.courier ? m_around.courier->outgoing(m_op) : nullptr;
    }

    std::string why;
    const Got got = m_outgoing ? m_outgoing->offer(m_items, &why) : Got::Away;

    m_offered = got == Got::Yes;
    return m_offered ? Turn::More : got == Got::Later ? Turn::Later : got == Got::Away ? Turn::Away : end(why);
}

void GetTask::over()
{
    if (code().empty())
    {
        return;
    }

    if (!m_outgoing && m_around.courier)
    {
        m_outgoing = m_around.courier->outgoing(m_op);
    }

    if (m_outgoing)
    {
        m_outgoing->failed(code());
    }
}

bool GetTask::begin(std::size_t item, std::uint64_t at)
{
    if (item > m_items.size() || (item < m_items.size() && at > m_items[item].size))
    {
        return false;
    }

    m_begun = true;
    m_at = item;
    m_skip = at;
    m_source.reset();
    m_before = 0;

    for (std::size_t i = 0; i < item; ++i)
    {
        m_before += m_items[i].size;
    }

    m_progress.items = item;
    m_progress.bytes = m_before + at;
    return true;
}

Task::Turn GetTask::give()
{
    std::size_t item = 0;
    std::uint64_t at = 0;
    std::string why;
    const Got asked = m_outgoing->begin(&item, &at, &why);

    if (asked == Got::Away || asked == Got::Failed)
    {
        return asked == Got::Away ? Turn::Away : end(why);
    }

    if (asked == Got::Yes && !begin(item, at))
    {
        return end("protocol");
    }

    if (!m_begun)
    {
        return Turn::Later;
    }

    while (m_at < m_items.size() && m_items[m_at].folder)
    {
        ++m_at;
        ++m_progress.items;
    }

    if (m_at < m_items.size())
    {
        return read();
    }

    const Got got = m_outgoing->arrived(&why);

    return got == Got::Yes ? end() : got == Got::Later ? Turn::Later : got == Got::Away ? Turn::Away : end(why);
}

void GetTask::close(const std::string& code)
{
    Piece piece;
    piece.item = std::uint32_t(m_at);
    piece.last = true;
    piece.code = code;
    piece.sha256 = code.empty() ? m_hash->finish() : std::string();

    m_outgoing->put(std::move(piece));

    if (!code.empty())
    {
        failed(code, m_paths[m_at]);
    }

    m_before += m_items[m_at].size;
    m_progress.bytes = m_before;
    m_progress.items += code.empty() ? 1 : 0;
    m_source.reset();
    m_skip = 0;
    ++m_at;
}

Task::Turn GetTask::read()
{
    std::string why;

    const Got room = m_outgoing->room(&why);
    if (room != Got::Yes)
    {
        return room == Got::Later ? Turn::Later : room == Got::Away ? Turn::Away : end(why);
    }

    m_progress.now = m_paths[m_at];

    if (!m_source)
    {
        m_source = m_around.disk.open(m_paths[m_at], &why);
        m_hash = std::make_unique<base::Sha256>();
        m_read = 0;
    }

    if (!m_source)
    {
        close(why);
        return Turn::More;
    }

    // A file that grows, such as a log, ends where it ended when it was looked at.
    const std::uint64_t end = m_read < m_skip ? m_skip : m_items[m_at].size;
    std::string bytes;

    if (m_read < end &&
        !m_source->read(m_read, std::size_t(std::min<std::uint64_t>(Piece::kMost, end - m_read)), &bytes))
    {
        close("failed");
        return Turn::More;
    }

    if (bytes.empty())
    {
        close("");
        return Turn::More;
    }

    m_hash->add(bytes);

    const bool known = m_read < m_skip;

    m_read += bytes.size();

    if (!known)
    {
        Piece piece;
        piece.item = std::uint32_t(m_at);
        piece.bytes = std::move(bytes);

        m_outgoing->put(std::move(piece));
        m_progress.bytes = m_before + m_read;
    }

    return Turn::More;
}

} // namespace updraft::files
