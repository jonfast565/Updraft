#include "updraft/manage/HostSession.h"

#include "updraft/base/Time.h"
#include "updraft/manage/Words.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace updraft::manage
{

using M = Messages;

// Lines go out in messages of a fitting size. Those from before wait until the console took the earlier ones; live ones
// that find no room are left out and counted, because a system does not stop writing its log for anybody.
struct HostSession::Reading
{
    HostSession& s;
    std::uint32_t id;
    int turn;
    bool live = false;
    std::uint32_t left = 0;
    std::vector<LogLine> held;
    std::size_t size = 0;

    void line(LogLine l)
    {
        l = Limits::tidy(std::move(l));
        size += l.source.size() + l.text.size() + 20;
        held.push_back(std::move(l));

        if (size >= M::kPart || held.size() >= M::kRows)
        {
            flush();
        }
    }

    bool room() const { return s.m_sent - s.m_acked < M::kWindow; }

    void flush()
    {
        if (held.empty())
        {
            return;
        }

        {
            std::unique_lock lock(s.m_lock);
            if (!live)
            {
                const auto rule = [this]
                {
                    return s.m_over || s.m_logTurn != turn || room();
                };

                s.m_wake.wait(lock, rule);
            }

            if (s.m_over || s.m_logTurn != turn)
            {
                return drop();
            }

            if (!room())
            {
                left += std::uint32_t(held.size());
                return drop();
            }
        }

        const std::string plain = Wire::encode(M::Lines
        {
            id,
            std::exchange(left, 0),
            std::move(held)
        });
        drop();

        {
            const std::lock_guard lock(s.m_lock);
            s.m_sent += plain.size();
        }

        s.m_line.send(plain);
    }

    void drop()
    {
        held.clear();
        size = 0;
    }
};

// How far a search is, a few times a second at most; the last word is said before its end.
struct HostSession::Searched
{
    using Clock = std::chrono::steady_clock;
    static constexpr auto kEvery = std::chrono::milliseconds(250);
    HostSession& s;
    std::uint32_t id;
    // milliseconds
    std::int64_t begin;
    std::int64_t length;
    std::int64_t at = begin;
    std::int64_t told = begin;
    Clock::time_point next = Clock::now() + kEvery;

    void reached(std::int64_t ms)
    {
        at = std::clamp(ms, begin - length, at);

        if (Clock::now() >= next)
        {
            tell();
        }
    }

    void tell()
    {
        if (std::exchange(told, at) == at)
        {
            return;
        }

        next = Clock::now() + kEvery;
        s.send(M::Progress
        {
            id,
            std::uint64_t(at),
            std::uint16_t((begin - at) * 1000 / length)
        });
    }
};

HostSession::HostSession(Options options, Events events)
    : m_opt(std::move(options)),
      m_events(std::move(events)),
      m_line({ fleet::SessionProof::Use::Manage, m_opt.session, m_opt.viewerKey, m_opt.machineId, m_opt.limits },
             this->events())
{}

HostSession::~HostSession()
{
    m_line.close();
}

session::HostLine::Events HostSession::events()
{
    session::HostLine::Events events;
    events.received = [this](const std::string& plain)
    {
        received(plain);
    };

    events.begin = [this]
    {
        begin();
    };

    events.stopping = [this]
    {
        const std::lock_guard lock(m_lock);
        m_over = true;
        m_wake.notify_all();
    };

    events.finish = [this](const std::string& reason)
    {
        return finish(reason);
    };

    events.ended = [this]
    {
        if (m_events.ended)
        {
            m_events.ended(m_summary);
        }
    };

    return events;
}

bool HostSession::over() const
{
    const std::lock_guard lock(m_lock);
    return m_over;
}

bool HostSession::stale(int turn) const
{
    const std::lock_guard lock(m_lock);
    return m_over || m_logTurn != turn;
}

void HostSession::begin()
{
    const auto machine = [this]
    {
        return over();
    };

    m_machine = m_opt.machine(machine);

    if (!m_machine)
    {
        return end("unsupported");
    }

    m_line.setLive();
    m_summary.started = true;
    send(M::Welcome
    {
        std::uint32_t(m_opt.limits.longest.count() / 1000),
        m_opt.control,
        m_opt.system
    });

    if (m_events.live)
    {
        m_events.live();
    }

    const auto work = [this]
    {
        answerAll();
    };

    m_answers = std::thread(work);
    const auto listener = [this]
    {
        readLogs();
    };

    m_logs = std::thread(listener);
}

std::string HostSession::finish(const std::string& reason)
{
    if (m_answers.joinable())
    {
        m_answers.join();
    }

    if (m_logs.joinable())
    {
        m_logs.join();
    }

    m_machine.reset();
    m_summary.reason = reason;

    if (m_summary.started)
    {
        m_summary.seconds = m_line.seconds();
    }

    return Wire::encode(M::Bye
    {
        reason
    });
}

void HostSession::answerAll()
{
    for (;;)
    {
        std::unique_lock lock(m_lock);
        const auto rule = [this]
        {
            return m_over || !m_questions.empty();
        };

        m_wake.wait(lock, rule);

        if (m_over)
        {
            return;
        }

        const Question question = std::move(m_questions.front());
        m_questions.pop_front();
        lock.unlock();
        const auto answerQuestion = [this](const auto& one)
        {
            answer(one);
        };

        std::visit(answerQuestion, question);
    }
}

template <class Part, class Item>
void HostSession::sendRows(Part part, const std::vector<Item>& items)
{
    std::size_t size = 0;
    for (const Item& i : items)
    {
        const std::size_t one = Wire::encode(Part
        {
            .id = 0,
            .items = { i }
        }).size();

        if (size + one > M::kPart || part.items.size() >= M::kRows)
        {
            send(part);
            part.items.clear();
            size = 0;
        }

        size += one;
        part.items.push_back(i);
    }

    if (!part.items.empty())
    {
        send(part);
    }
}

void HostSession::answer(const M::List& q)
{
    const std::string reason = sendList(q);
    send(M::Done
    {
        q.id,
        reason
    });
}

std::string HostSession::sendList(const M::List& q)
{
    if (q.what == M::What::Services)
    {
        return sendServices(q.id);
    }

    return q.what == M::What::Processes ? sendProcesses(q.id) : sendSources(q.id);
}

std::string HostSession::sendServices(std::uint32_t id)
{
    auto found = m_machine->services();

    if (found.items.size() > Limits::kServices)
    {
        found.items.resize(Limits::kServices);
    }

    for (Service& service : found.items)
    {
        service = Limits::tidy(std::move(service));
    }

    const auto isNameless = [](const Service& service)
    {
        return service.name.empty();
    };

    std::erase_if(found.items, isNameless);
    sendRows(M::Services
    {
        .id = id,
        .items = {}
    }, found.items);
    return found.reason;
}

std::string HostSession::sendProcesses(std::uint32_t id)
{
    auto found = m_machine->processes();
    const auto now =
        std::chrono::duration_cast<std::chrono::milliseconds>(base::Time::now().time_since_epoch()).count();

    if (found.items.size() > Limits::kProcesses)
    {
        found.items.resize(Limits::kProcesses);
    }

    for (Process& process : found.items)
    {
        process = Limits::tidy(std::move(process));
    }

    sendRows(M::Processes
    {
        .id = id,
        .ms = std::uint64_t(now),
        .cores = std::max(1U, std::thread::hardware_concurrency()),
        .items = {}
    },
             found.items);
    return found.reason;
}

std::string HostSession::sendSources(std::uint32_t id)
{
    auto found = m_machine->sources();

    if (found.items.size() > Limits::kSources)
    {
        found.items.resize(Limits::kSources);
    }

    for (std::string& source : found.items)
    {
        source = Limits::cut(source, Limits::kName);
    }

    sendRows(M::Sources
    {
        .id = id,
        .items = {}
    }, found.items);
    return found.reason;
}

void HostSession::answer(const M::Act& q)
{
    const std::string what = std::string(Words::of(q.op)) + ' ' + q.name;
    act(q.id, what, m_opt.control ? m_machine->act(q.op, q.name) : "view-only");
}

// The record names the process, never its arguments.
void HostSession::answer(const M::End& q)
{
    std::string name;
    const std::string code = endProcess(q, &name);
    act(q.id,
        (q.force ? "Kill process " : "End process ") + std::to_string(q.pid) + (name.empty() ? "" : " (" + name + ")"),
        code);
}

std::string HostSession::endProcess(const M::End& q, std::string* name)
{
    if (!m_opt.control)
    {
        return "view-only";
    }

    const auto all = m_machine->processes();
    const auto matches = [&](const Process& p)
    {
        return p.pid == q.pid && p.started == q.started;
    };

    const auto it = std::ranges::find_if(all.items, matches);

    if (it == all.items.end())
    {
        return all.reason.empty() ? "gone" : all.reason;
    }

    *name = Limits::cut(it->name, Limits::kName);
    return it->fixed.empty() ? m_machine->end(q.pid, q.started, q.force) : it->fixed;
}

void HostSession::act(std::uint32_t id, const std::string& what, const std::string& code)
{
    ++m_summary.acts;

    if (m_events.acted)
    {
        m_events.acted({ what, code }); // before the console hears of it
    }

    send(M::Done
    {
        id,
        code
    });
}

void HostSession::readLogs()
{
    int done = 0;
    for (;;)
    {
        std::unique_lock lock(m_lock);
        const auto rule = [&]
        {
            return m_over || (m_log && m_logTurn != done);
        };

        m_wake.wait(lock, rule);

        if (m_over)
        {
            return;
        }

        const M::ReadLog log = *m_log;
        const int turn = done = m_logTurn;
        lock.unlock();
        Reading reading{ *this, log.id, turn };
        const auto now =
            std::chrono::duration_cast<std::chrono::milliseconds>(base::Time::now().time_since_epoch()).count();
        Searched searched{ *this, log.id, now, std::int64_t(log.filter.minutes) * 60 * 1000 };
        Machine::Sink sink;
        sink.line = [&reading](LogLine l)
        {
            reading.line(std::move(l));
        };

        sink.flush = [&reading]
        {
            reading.flush();
        };

        sink.past = [&](const std::string& code)
        {
            reading.flush();
            reading.live = true;

            if (stale(turn))
            {
                return;
            }

            searched.tell();
            send(M::Done
            {
                log.id,
                code
            });
        };

        sink.stopped = [this, turn]
        {
            return stale(turn);
        };

        sink.enough = [this, turn]
        {
            const std::lock_guard guard(m_lock);
            return m_finished == turn;
        };

        sink.reached = [&searched](std::int64_t ms)
        {
            searched.reached(ms);
        };

        const std::string why = m_machine->log(log.filter, sink);
        reading.flush();

        if ((!why.empty() || !reading.live) && !stale(turn))
        {
            send(M::Done
            {
                log.id,
                why
            });
        }
    }
}

void HostSession::setLog(std::optional<M::ReadLog> log)
{
    const std::lock_guard lock(m_lock);
    m_log = std::move(log);
    ++m_logTurn;
    m_wake.notify_all();
}

void HostSession::received(const std::string& plain)
{
    const auto wire = Wire::decode(plain);

    if (!wire)
    {
        return end("protocol");
    }

    const bool early = std::holds_alternative<M::Ready>(*wire) || std::holds_alternative<M::Ping>(*wire) ||
                       std::holds_alternative<M::Bye>(*wire);
    bool ready = false;

    {
        const std::lock_guard lock(m_lock);

        if (m_over)
        {
            return;
        }

        ready = m_ready;
    }

    if (!ready && !early)
    {
        return end("protocol");
    }

    const auto handleMessage = [this](const auto& x)
    {
        on(x);
    };

    std::visit(handleMessage, *wire);
}

void HostSession::on(const M::Ready&)
{
    {
        const std::lock_guard lock(m_lock);

        if (!std::exchange(m_ready, true))
        {
            return m_line.begin();
        }
    }

    end("protocol");
}

void HostSession::on(const M::FinishLog& m)
{
    const std::lock_guard lock(m_lock);

    if (m_log && m_log->id == m.id)
    {
        m_finished = m_logTurn; // else it is over, or another one took its place
    }
}

void HostSession::on(const M::Ack& m)
{
    {
        const std::lock_guard lock(m_lock);

        if (m.total >= m_acked && m.total <= m_sent)
        {
            m_acked = m.total;
            m_wake.notify_all();
            return;
        }
    }

    end("protocol");
}

void HostSession::ask(Question q)
{
    {
        const std::lock_guard lock(m_lock);

        if (m_questions.size() < kMaxWaiting)
        {
            m_questions.push_back(std::move(q));
            m_wake.notify_all();
            return;
        }
    }

    end("protocol");
}

} // namespace updraft::manage
