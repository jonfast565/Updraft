#include "updraft/files/HostTalk.h"

#include "TreeWalk.h"

#include <algorithm>

namespace updraft::files
{

using M = Messages;

namespace
{

constexpr std::size_t kCounted = 1'000'000; // files that are counted before they are deleted

} // namespace

std::size_t HostTalk::sizeOf(const Entry& e)
{
    return e.name.size() + e.target.size() + 30;
}

std::size_t HostTalk::sizeOf(const Listed& l)
{
    return l.path.size() + l.to.size() + l.detail.size() + l.progress.now.size() + 200;
}

HostTalk::HostTalk(Latch& latch, const Disk& disk, const Reach& reach, OperationDesk& desk, Exchange& exchange,
                   Options options)
    : m_latch(latch),
      m_disk(disk),
      m_reach(reach),
      m_desk(desk),
      m_exchange(exchange),
      m_opt(std::move(options))
{}

HostTalk::~HostTalk() = default;

void HostTalk::welcome()
{
    m_exchange.say(M::Welcome
    {
        m_opt.seconds,
        m_opt.change,
        m_opt.limited,
        m_opt.atOnce,
        m_opt.system
    });
    tell();
    m_desk.back(m_opt.account);
}

bool HostTalk::received(const Wire::Any& message, std::size_t size)
{
    if (const auto good = m_exchange.received(message, size))
    {
        return *good;
    }

    const bool asks = std::holds_alternative<M::List>(message) || std::holds_alternative<M::Measure>(message) ||
                      std::holds_alternative<M::Add>(message) || std::holds_alternative<M::Alter>(message);
    if (!asks)
    {
        return false;
    }

    const Latch::Hold hold(m_latch);

    m_asked.emplace_back(message, size);
    m_held += size;
    return m_asked.size() <= kWaiting && m_held <= kHeld;
}

void HostTalk::done(std::uint32_t id, const std::string& code, std::uint64_t number)
{
    m_exchange.say(M::Done
    {
        id,
        code,
        number
    });
}

bool HostTalk::next()
{
    Wire::Any question;

    {
        const Latch::Hold hold(m_latch);

        if (m_asked.empty())
        {
            return false;
        }

        question = std::move(m_asked.front().first);
        m_held -= m_asked.front().second;
        m_asked.pop_front();
    }

    const auto begin = [this](const auto& q)
    {
        if constexpr (requires { this->begin(q); })
        {
            this->begin(q);
        }
    };

    std::visit(begin, question);
    return true;
}

bool HostTalk::answer()
{
    if (m_walk)
    {
        measure();
        return true;
    }

    if (!m_listing)
    {
        return next();
    }

    if (!m_exchange.room())
    {
        return false;
    }

    sendEntries();
    return true;
}

void HostTalk::begin(const M::List& q)
{
    m_id = q.id;
    m_listing = true;
    m_end.clear();
    m_entries.clear();

    if (q.folder.empty())
    {
        m_entries = m_reach.roots();
    }
    else if (m_end = m_reach.refusal(q.folder, Reach::Use::Look); m_end.empty())
    {
        m_end = m_disk.list(q.folder, &m_entries);
    }

    if (m_entries.size() > M::kEntries)
    {
        m_entries.resize(M::kEntries);
        m_end = "more";
    }

    std::ranges::reverse(m_entries);
}

void HostTalk::sendEntries()
{
    if (m_entries.empty())
    {
        m_listing = false;
        return done(m_id, m_end);
    }

    M::Entries part
    {
        m_id,
        {}
    };

    std::size_t size = 0;
    while (!m_entries.empty() && part.items.size() < M::kRows && size < M::kPart)
    {
        Entry& e = m_entries.back();

        // a name that is no text can't be named; what it looks like is shown
        size += sizeOf(e);
        part.items.push_back(std::move(e));
        m_entries.pop_back();
    }

    m_exchange.sendCounted(part);
}

void HostTalk::begin(const M::Measure& q)
{
    m_id = q.id;
    m_walk = std::make_unique<TreeWalk>(m_disk, m_reach, q.paths, Reach::Use::Look, kCounted);
}

void HostTalk::measure()
{
    if (m_walk->step())
    {
        return;
    }

    m_exchange.say(M::Measured
    {
        m_id,
        m_walk->found().size(),
        m_walk->bytes()
    });
    done(m_id, m_walk->code());
    m_walk.reset();
}

std::string HostTalk::refused(const Operation& op) const
{
    if (op.changes() && !m_opt.change)
    {
        return "files-change-off";
    }

    // what is refused anyway is refused at once; the task asks again when it begins
    for (const std::string& path : op.paths)
    {
        const bool uproots = op.kind == Operation::Kind::Delete || op.kind == Operation::Kind::Move ||
                             op.kind == Operation::Kind::Rename;
        const std::string why = op.kind == Operation::Kind::Send
                                    ? ""
                                    : m_reach.refusal(path, uproots ? Reach::Use::Uproot : Reach::Use::Look);
        if (!why.empty())
        {
            return why;
        }
    }

    const bool goes = op.kind != Operation::Kind::Rename && !op.to.empty();

    return goes ? m_reach.refusal(op.to, Reach::Use::Write) : "";
}

void HostTalk::begin(const M::Add& q)
{
    if (const std::string why = refused(q.op); !why.empty())
    {
        return done(q.id, why);
    }

    Operation op = q.op;

    op.account = m_opt.account;
    op.by = m_opt.by;

    const std::uint64_t number = m_desk.add(std::move(op));

    m_acts += number ? 1 : 0;
    done(q.id, number ? "" : "full", number);
}

std::string HostTalk::altered(const M::Alter& q)
{
    // whoever may only look has a say in what they asked for themselves
    const auto rows = m_desk.rows();

    const auto matches = [&](const FileBook::Row& r)
    {
        return r.op.number == q.number;
    };

    const auto row = std::ranges::find_if(rows, matches);

    if (row == rows.end())
    {
        return "gone";
    }

    if (!m_opt.change && row->op.account != m_opt.account)
    {
        return "files-change-off";
    }

    const bool good = q.change == M::Change::Pause    ? m_desk.pause(q.number)
                      : q.change == M::Change::Resume ? m_desk.resume(q.number)
                                                      : m_desk.remove(q.number);

    return good ? "" : "over";
}

void HostTalk::begin(const M::Alter& q)
{
    done(q.id, altered(q), q.number);
}

void HostTalk::tell()
{
    const auto rows = m_desk.rows(m_told);

    if (m_toldAll && rows.empty())
    {
        return;
    }

    M::Rows part
    {
        !std::exchange(m_toldAll, true),
        false,
        {}
    };

    std::size_t size = 0;
    for (const FileBook::Row& row : rows)
    {
        if (size >= M::kPart || part.items.size() == M::kRows)
        {
            m_exchange.say(part);
            part.items.clear();
            size = 0;
        }

        m_told = std::max(m_told, row.revision);
        part.items.push_back(Listed::of(row, m_opt.account));
        size += sizeOf(part.items.back());
    }

    part.last = true;
    m_exchange.say(part);
}

} // namespace updraft::files
