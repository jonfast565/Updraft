#include "SendTask.h"

#include "updraft/base/Text.h"
#include "updraft/files/Names.h"

#include <algorithm>
#include <set>

namespace updraft::files
{

using Got = Courier::Got;

std::string SendTask::pathOf(const Item& item) const
{
    if (!m_around.foreign)
    {
        return Names::join(m_op.to, item.path);
    }

    std::string path = m_op.to;

    for (const std::string& part : base::Text::split(item.path, '/'))
    {
        path = Names::join(path, m_around.disk.fitting(part));
    }

    return path;
}

void SendTask::over()
{
    if (m_incoming)
    {
        m_incoming->finished(code());
    }
}

Task::Turn SendTask::step()
{
    if (!m_incoming)
    {
        m_incoming = m_around.courier ? m_around.courier->incoming(m_op) : nullptr;
    }

    if (!m_incoming)
    {
        return Turn::Away;
    }

    if (!m_progress.counted)
    {
        return hear();
    }

    if (m_recalling)
    {
        return recall();
    }

    return m_filling ? take() : prepare();
}

bool SendTask::asked(const std::string& name) const
{
    return std::ranges::find(m_op.paths, name) != m_op.paths.end();
}

// Only what was announced: each thing begins with one of the names in the operation, and its folder came before it.
std::string SendTask::check()
{
    std::set<std::string> folders;
    std::set<std::string> seen;
    for (const Item& item : m_items)
    {
        const std::size_t slash = item.path.rfind('/');
        std::string top = item.path.substr(0, item.path.find('/'));
        const bool placed = slash == std::string::npos || folders.contains(item.path.substr(0, slash));

        // whoever asked for it knew it without its wrapping
        if (m_around.foreign && !item.folder && top == item.path && top.ends_with(Names::kWrapped) && !asked(top))
        {
            top.resize(top.size() - Names::kWrapped.size());
        }

        if (!item.valid() || !placed || !asked(top) ||
            !seen.insert(item.path).second)
        {
            return "protocol";
        }

        if (item.folder)
        {
            folders.insert(item.path);
        }

        m_progress.ofBytes += item.size;
    }

    return {};
}

Task::Turn SendTask::hear()
{
    std::string why = m_around.reach.refusal(m_op.to, Reach::Use::Write);

    if (!why.empty())
    {
        return end(why, m_op.to);
    }

    const Got got = m_incoming->items(&m_items, &why);
    if (got != Got::Yes)
    {
        return got == Got::Later ? Turn::Later : got == Got::Away ? Turn::Away : end(why);
    }

    if (why = check(); why.empty())
    {
        why = noRoom(m_op.to, m_progress.ofBytes);
    }

    if (!why.empty())
    {
        return end(why, m_op.to);
    }

    m_progress.ofItems = m_items.size();
    m_progress.counted = true;
    return Turn::More;
}

std::string SendTask::makeFolder(const Item& item, const std::string& path)
{
    const std::string why = m_around.disk.makeFolder(path);
    const bool inside = item.path.find('/') != std::string::npos;

    return why == "exists" && (m_op.replace || m_again || inside) ? "" : why;
}

std::string SendTask::open(const Item& item, const std::string& path)
{
    Entry there;
    const bool exists = m_around.disk.look(path, &there).empty();

    if (exists && m_again && there.size == item.size && there.changed == item.changed)
    {
        return {}; // from before the break
    }

    if (exists && (!m_op.replace || there.kind != Entry::Kind::File))
    {
        return "exists";
    }

    m_filling = std::make_unique<Filling>(m_around.disk, path, m_op.number, m_at);

    m_progress.half = m_filling->filled();

    const std::string why = m_filling->begin(m_again);

    m_recalling = why.empty() && m_filling->size() > 0;
    return why;
}

Task::Turn SendTask::prepare()
{
    if (m_at == m_items.size())
    {
        return end();
    }

    const Item& item = m_items[m_at];
    const std::string path = pathOf(item);

    m_progress.now = path;

    const std::string barred = m_around.reach.refusal(path, Reach::Use::Write);
    const std::string why = !barred.empty() ? barred : item.folder ? makeFolder(item, path) : open(item, path);
    if (!why.empty() || !m_filling)
    {
        m_flows = m_flows && item.folder;
        through(why);
    }
    else if (!m_recalling && !m_flows)
    {
        m_incoming->from(m_at, 0);
        m_flows = true;
    }

    return Turn::More;
}

Task::Turn SendTask::recall()
{
    std::string why;

    if (m_filling->recall(&why))
    {
        return Turn::More;
    }

    m_recalling = false;

    // longer than it should be: it isn't the same file any more
    if (!why.empty() || m_filling->size() > m_items[m_at].size)
    {
        m_filling->drop();
        m_filling = std::make_unique<Filling>(m_around.disk, pathOf(m_items[m_at]), m_op.number, m_at);

        if (why = m_filling->begin(false); !why.empty())
        {
            through(why);
            return Turn::More;
        }
    }

    m_progress.bytes = m_before + m_filling->size();
    m_incoming->from(m_at, m_filling->size());
    m_flows = true;
    return Turn::More;
}

Task::Turn SendTask::take()
{
    Piece piece;
    std::string why;
    const Got got = m_incoming->next(&piece, &why);

    if (got == Got::Later || got == Got::Away)
    {
        return got == Got::Later ? Turn::Later : Turn::Away;
    }

    if (got == Got::Failed)
    {
        m_filling->drop();
        m_filling.reset();
        return end(why, m_progress.now);
    }

    m_incoming->dealtWith(piece.bytes.size());

    if (piece.item != m_at)
    {
        return Turn::More; // of one that could not be taken
    }

    why = piece.code;

    if (why.empty() && m_filling->size() + piece.bytes.size() > m_items[m_at].size)
    {
        why = "protocol";
    }

    why = why.empty() ? m_filling->add(piece.bytes) : why;
    m_progress.bytes = m_before + m_filling->size();

    if (why.empty() && piece.last)
    {
        if (m_around.foreign)
        {
            m_around.disk.markForeign(m_filling->filled());
        }

        why = m_filling->finish(piece.sha256, m_op.replace, m_items[m_at].changed);
        through(why);
        return Turn::More;
    }

    if (!why.empty())
    {
        m_filling->drop();
        m_flows = m_flows && piece.last;
        through(why);
    }

    return why == "full" ? end() : Turn::More;
}

void SendTask::through(const std::string& why)
{
    if (!why.empty())
    {
        failed(why, pathOf(m_items[m_at]));
    }

    m_before += m_items[m_at].size;
    m_progress.bytes = m_before;
    m_progress.items += why.empty() ? 1 : 0;
    m_progress.half.clear();
    m_filling.reset();
    ++m_at;
}

void SendTask::drop()
{
    if (m_filling)
    {
        m_filling->drop();
        m_filling.reset();
    }
}

} // namespace updraft::files
