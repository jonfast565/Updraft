#include "updraft/agent/WorkControl.h"

#include "updraft/agent/Voice.h"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace updraft::agent
{

WorkControl::WorkControl(Voice& voice, io::Scheduler& scheduler, Tell tell)
    : m_voice(voice),
      m_tell(std::move(tell)),
      m_timer(scheduler)
{
    m_timer.setRepeating(true);

    const auto onDue = [this]
    {
        expire();
    };

    m_timer.setCallback(onDue);
}

void WorkControl::add(std::unique_ptr<Work> work)
{
    m_works.push_back(std::move(work));
}

Work* WorkControl::find(const WorkRef& work) const
{
    if (!work.job && work.command.empty())
    {
        return nullptr;
    }

    const auto holds = [&](const auto& one)
    {
        return one->holds(work);
    };

    const auto found = std::ranges::find_if(m_works, holds);

    return found == m_works.end() ? nullptr : found->get();
}

WorkAnswer WorkControl::ask(Work* work, Op op, const WorkRef& ref)
{
    if (!work)
    {
        return { "no-job" };
    }

    switch (op)
    {
    case Op::Stop:
        return work->stop(ref);
    case Op::Pause:
        return work->pause(ref);
    case Op::Resume:
        break;
    }

    return work->resume(ref);
}

// The answer of the work, a line in the history, and the pause's lease.
WorkAnswer WorkControl::control(Op op, const WorkRef& ref, std::optional<base::TimePoint> until)
{
    Work* work = find(ref);
    const std::string what =
        std::string(work ? work->name() : "work") + " " + (ref.job ? "job " + std::to_string(ref.job) : ref.command);
    const bool leased = !work || work->pauseEnds();
    const WorkAnswer answer = ask(work, op, ref);
    const std::string how = !answer.refusal.empty() ? "refused (" + answer.refusal + ")"
                            : answer.pending        ? "asked; it takes effect at its next safe point"
                                                    : "done";

    m_voice.record(answer.refusal.empty() ? "info" : "warn", fleet::JobControl::opName(op) + " " + what + ": " + how);

    if (!answer.refusal.empty() || !leased)
    {
        return answer;
    }

    if (op == Op::Pause)
    {
        startLease(ref, until);
    }
    else
    {
        ended(ref);
    }

    return answer;
}

void WorkControl::startLease(const WorkRef& work, std::optional<base::TimePoint> until)
{
    const base::TimePoint cap = m_voice.now() + std::chrono::hours(kMaxPauseHours);

    m_until[work.key()] = until ? std::min(*until, cap) : cap;

    if (!m_timer.isActive())
    {
        m_timer.start(m_checkEvery);
    }
}

// A pause that reached its limit ends as if resumed; the work goes on.
void WorkControl::expire()
{
    const base::TimePoint now = m_voice.now();
    std::vector<std::string> due;

    for (const auto& [key, until] : m_until)
    {
        if (until <= now)
        {
            due.push_back(key);
        }
    }

    for (const std::string& key : due)
    {
        m_until.erase(key);

        const WorkRef work = key.starts_with("job:") ? WorkRef{ {}, std::atoi(key.c_str() + 4) } : WorkRef{ key, 0 };

        m_voice.record("info", "the pause of " + key + " reached its time limit; it goes on");
        control(Op::Resume, work);
    }

    if (m_until.empty())
    {
        m_timer.stop();
    }
}

// The work's own (not final) result says it is paused, or going again with `goingCode` (started | queued).
void WorkControl::paused(const std::string& command, bool on, const std::string& goingCode)
{
    m_voice.event("workChanged", base::Json().set("command", command).set("state", on ? "paused" : "running"));

    if (!command.empty())
    {
        m_tell(command, on ? "paused" : goingCode);
    }
}

void WorkControl::ended(const WorkRef& work)
{
    m_until.erase(work.key());
}

base::Json WorkControl::list() const
{
    base::Json all = base::Json::Array{};

    for (const auto& work : m_works)
    {
        work->list(&all);
    }

    return all;
}

std::string WorkControl::inTheWay() const
{
    for (const auto& work : m_works)
    {
        if (std::string what = work->inTheWay(); !what.empty())
        {
            return what;
        }
    }

    return {};
}

} // namespace updraft::agent
