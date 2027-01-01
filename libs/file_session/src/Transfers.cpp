#include "updraft/file_session/Transfers.h"

#include "updraft/files/Names.h"

#include <algorithm>

namespace updraft::file_session
{

using files::FileBook;
using files::FileQueue;
using files::Listed;
using files::Operation;
using State = FileBook::State;

namespace
{

constexpr int kAtOnce = 16; // the machine says how many it does, so here none waits

} // namespace

std::string Transfers::name(const Operation& op)
{
    return files::Names::last(op.paths.front());
}

Transfers::Transfers(Options options)
    : m_disk(files::Disk::here(false)),
      m_reach(*m_disk, {}, {}),
      m_most(options.most)
{
    FileQueue::Options queue;
    queue.store = options.store;
    queue.atOnce = kAtOnce;
    queue.changed = std::move(options.changed);

    // The courier is looked up when one begins, and an operation holds it on to its end.
    queue.around = [this](const Operation&)
    {
        files::Task::Around around
        {
            *m_disk,
            m_reach,
            {},
            m_most,
            true
        };

        around.courier = courier();
        return around;
    };

    m_queue = std::make_unique<FileQueue>(*m_disk, std::move(queue));
}

std::shared_ptr<files::Courier> Transfers::courier() const
{
    const std::lock_guard lock(m_lock);

    return m_courier;
}

void Transfers::join(std::shared_ptr<files::Courier> courier)
{
    const bool there = courier != nullptr;

    {
        const std::lock_guard lock(m_lock);

        m_courier = std::move(courier);
    }

    if (there)
    {
        m_queue->back({});
    }

    m_queue->wake();
}

// What one side sends, the other gets.
void Transfers::begin(std::uint64_t number, const Operation& asked, const std::vector<std::string>& mine)
{
    Operation op;
    op.other = number;
    op.replace = asked.replace;

    if (asked.kind == Operation::Kind::Send)
    {
        op.kind = Operation::Kind::Get;
        op.paths = mine;
    }
    else
    {
        op.kind = Operation::Kind::Send;
        op.to = mine.front();

        for (const std::string& path : asked.paths)
        {
            op.paths.push_back(files::Names::last(path));
        }
    }

    m_queue->add(std::move(op));
}

std::optional<FileBook::Row> Transfers::find(std::uint64_t number) const
{
    for (FileBook::Row& row : m_queue->rows())
    {
        if (row.op.other == number)
        {
            return std::move(row);
        }
    }

    return std::nullopt;
}

Transfers::Unsettled Transfers::told(const std::vector<Listed>& rows, bool all)
{
    Unsettled out;
    const auto mine = m_queue->rows();

    const auto at = [&](std::uint64_t number)
    {
        const auto why = [](const FileBook::Row& row)
        {
            return row.op.other;
        };

        return std::ranges::find(mine, number, why);
    };

    for (const Listed& row : rows)
    {
        const bool travels = row.kind == Operation::Kind::Get || row.kind == Operation::Kind::Send;
        if (!travels || !row.mine || !row.command.empty())
        {
            continue;
        }

        auto here = at(row.number);

        // the machine began to count anew: this is another one
        if (here != mine.end() && (here->op.kind == row.kind || files::Names::last(row.path) != name(here->op)))
        {
            m_queue->remove(here->op.number);
            here = mine.end();
        }

        if (here == mine.end() && row.state == State::Running)
        {
            out.unknown.push_back(row.number);
        }

        if (here == mine.end())
        {
            continue;
        }

        if (here->over())
        {
            if (row.state == State::Running)
            {
                out.over.emplace_back(row.number, here->state == State::Removed ? "removed" : here->code);
            }

            continue;
        }

        // it went wrong or was taken away there; what is done there ends here by itself
        if (row.state == State::Failed || row.state == State::Removed)
        {
            m_queue->remove(here->op.number);
        }
        else if (row.state == State::Running && here->state == State::Away)
        {
            m_queue->resume(here->op.number);
        }
        else if (row.state == State::Away)
        {
            out.waiting.push_back(row.number);
        }
    }

    if (!all)
    {
        return out;
    }

    // what the machine has forgotten never goes on
    for (const FileBook::Row& row : mine)
    {
        const auto hasNumber = [&](const Listed& l)
        {
            return l.number == row.op.other;
        };

        const bool known = std::ranges::any_of(rows, hasNumber);
        if (!known && !row.over())
        {
            m_queue->remove(row.op.number);
        }
    }

    return out;
}

std::string Transfers::problem(std::uint64_t number) const
{
    const auto row = find(number);

    return row ? row->code : "";
}

std::vector<std::string> Transfers::places(std::uint64_t number) const
{
    const auto row = find(number);
    std::vector<std::string> out;

    if (!row || row->op.kind != Operation::Kind::Send)
    {
        return out;
    }

    for (const std::string& name : row->op.paths)
    {
        out.push_back(files::Names::join(row->op.to, m_disk->fitting(name)));
    }

    return out;
}

} // namespace updraft::file_session
