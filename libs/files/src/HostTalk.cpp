#include "updraft/files/HostTalk.h"

#include "DiskPages.h"
#include "TreeWalk.h"

#include <algorithm>

namespace updraft::files
{

using M = Messages;

namespace
{

constexpr std::size_t kCounted = 1'000'000; // files that are counted before they are deleted

} // namespace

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
      m_opt(std::move(options)),
      m_pages(std::make_unique<DiskPages>(disk, reach,
                                          [this]
                                          {
                                              return meanwhile();
                                          }))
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

    const bool asks = std::holds_alternative<M::Page>(message) || std::holds_alternative<M::There>(message) ||
                      std::holds_alternative<M::Measure>(message) || std::holds_alternative<M::Inspect>(message) ||
                      std::holds_alternative<M::Peek>(message) || std::holds_alternative<M::Find>(message) ||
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

bool HostTalk::isLong(const Wire::Any& question)
{
    return std::holds_alternative<M::Peek>(question) || std::holds_alternative<M::Page>(question);
}

// What is long waits until there is room for it. While something large is read, what needs the same folder waits, too,
// and what would begin work of its own.
bool HostTalk::waits(const Wire::Any& question, bool room) const
{
    const auto* page = std::get_if<M::Page>(&question);
    const bool own = std::holds_alternative<M::Find>(question) || std::holds_alternative<M::Measure>(question);

    return (isLong(question) && !room) ||
           (m_within > 0 && (own || (page && !page->look.found && m_pages->isReading(page->look.folder))));
}

bool HostTalk::meanwhile()
{
    if (m_opt.stopping && m_opt.stopping())
    {
        return false;
    }

    if (m_within < 3)
    {
        ++m_within;
        next();
        --m_within;
    }

    if (const auto now = std::chrono::steady_clock::now(); now - m_saidBetween > std::chrono::milliseconds(250))
    {
        m_saidBetween = now;
        tell();
    }

    return true;
}

bool HostTalk::next()
{
    Wire::Any question;
    const bool room = m_exchange.room();

    const auto isNow = [this, room](const auto& one)
    {
        return !waits(one.first, room);
    };

    {
        const Latch::Hold hold(m_latch);

        // outside of a large one they keep their order
        const auto it = m_within > 0 ? std::ranges::find_if(m_asked, isNow) : m_asked.begin();

        if (it == m_asked.end() || !isNow(*it))
        {
            return false;
        }

        question = std::move(it->first);
        m_held -= it->second;
        m_asked.erase(it);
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

    return next() || search();
}

void HostTalk::begin(const M::Page& q)
{
    M::Paged out;
    const std::string why = m_pages->page(q, &out);

    if (why.empty())
    {
        m_exchange.sendCounted(out);
    }

    done(q.id, why);
}

void HostTalk::begin(const M::There& q)
{
    M::Present out;

    out.id = q.id;

    for (const std::string& path : q.paths)
    {
        Entry e;
        if (m_reach.refusal(path, Reach::Use::Look).empty() && m_disk.look(path, &e).empty())
        {
            out.paths.push_back(path);
        }
    }

    m_exchange.say(out);
    done(q.id, "");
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

void HostTalk::begin(const M::Inspect& q)
{
    M::Inspected out;
    std::string why = m_reach.refusal(q.path, Reach::Use::Look);

    out.id = q.id;
    why = why.empty() ? m_disk.inspect(q.path, &out.entry, &out.facts) : why;

    if (why.empty())
    {
        m_exchange.say(out);
    }

    done(q.id, why);
}

// What is in a file leaves the machine by this, too: it is written down like a file that was got.
std::string HostTalk::peek(const M::Peek& q)
{
    std::string why = m_reach.refusal(q.path, Reach::Use::Look);
    const auto file = why.empty() ? m_disk.open(q.path, &why) : nullptr;

    if (!file)
    {
        return why;
    }

    M::Part part
    {
        q.id,
        q.at,
        file->size(),
        {}
    };

    if (q.at < part.size && !file->read(q.at, q.most, &part.bytes))
    {
        return "failed";
    }

    if (m_opt.looked && (m_looked.size() >= kLooked || m_looked.insert(q.path).second))
    {
        m_opt.looked(q.path);
    }

    m_exchange.sendCounted(part);

    return {};
}

void HostTalk::begin(const M::Peek& q)
{
    done(q.id, peek(q));
}

void HostTalk::begin(const M::Find& q)
{
    if (m_pages->searching())
    {
        m_pages->stop();
        done(m_searching, "over");
    }

    if (q.text.empty())
    {
        return done(q.id, "");
    }

    m_pages->find(q.folder, q.text);
    m_searching = q.id;
    m_saidFound = {};
}

// A folder at a time, and now and then how far it is.
bool HostTalk::search()
{
    if (!m_pages->searching())
    {
        return false;
    }

    const bool more = m_pages->step();
    const auto now = std::chrono::steady_clock::now();

    if (more && now - m_saidFound < std::chrono::milliseconds(300))
    {
        return true;
    }

    m_saidFound = now;
    m_exchange.say(M::Found
    {
        m_searching,
        m_pages->looked(),
        std::uint32_t(m_pages->found())
    });

    if (!more)
    {
        done(m_searching, m_pages->code());
    }

    return true;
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
