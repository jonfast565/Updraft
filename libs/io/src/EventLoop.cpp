#include "updraft/io/EventLoop.h"

#include "system/Waker.h"

#include <algorithm>
#include <utility>

namespace updraft::io
{

EventLoop::EventLoop()
    : m_waker(Waker::make())
{}

EventLoop::~EventLoop() = default;

void EventLoop::stop()
{
    m_stop = true;
    m_waker->wake();
}

void EventLoop::post(Callback cb)
{
    {
        std::lock_guard lock(m_postLock);

        m_posted.push_back(std::move(cb));
    }

    m_waker->wake();
}

EventLoop::Id EventLoop::after(std::chrono::milliseconds delay, Callback cb)
{
    const Id id = m_next++;
    const auto when = Clock::now() + delay;

    m_timers.emplace(id, std::make_pair(when, std::move(cb)));
    m_timerOrder.emplace(when, id);
    return id;
}

void EventLoop::cancel(Id timer)
{
    m_timers.erase(timer);
} // its m_timerOrder entry is skipped when it comes up

EventLoop::Id EventLoop::watch(int fd, int events, FdCallback cb)
{
    const Id id = m_next++;

    m_watches.emplace(id, Watch
    {
        fd,
        events,
        std::move(cb)
    });
    return id;
}

void EventLoop::modify(Id watcher, int events)
{
    if (const auto it = m_watches.find(watcher); it != m_watches.end())
    {
        it->second.events = events;
    }
}

void EventLoop::unwatch(Id watcher)
{
    m_watches.erase(watcher);
}

int EventLoop::pollTimeoutMs() const
{
    for (const auto& [when, id] : m_timerOrder)
    {
        if (!m_timers.count(id))
        {
            continue;
        }

        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(when - Clock::now()).count();

        return int(std::clamp<long long>(left + 1, 0, 60'000)); // +1: never wake a hair early and spin
    }

    return 60'000;
}

void EventLoop::runPosted()
{
    std::vector<Callback> batch;

    {
        std::lock_guard lock(m_postLock);

        batch.swap(m_posted);
    }

    for (Callback& cb : batch)
    {
        cb();
    }
}

void EventLoop::runTimers()
{
    const auto now = Clock::now();
    while (!m_timerOrder.empty() && m_timerOrder.begin()->first <= now)
    {
        const Id id = m_timerOrder.begin()->second;

        m_timerOrder.erase(m_timerOrder.begin());

        const auto it = m_timers.find(id);

        if (it == m_timers.end())
        {
            continue; // cancelled
        }

        Callback cb = std::move(it->second.second);

        m_timers.erase(it);
        cb();
    }
}

// A callback may unwatch any watcher, its own included: each is looked up again before it runs.
void EventLoop::dispatch(const std::vector<std::pair<Id, int>>& ready)
{
    for (const auto& [id, mask] : ready)
    {
        const auto it = m_watches.find(id);

        if (!mask || it == m_watches.end())
        {
            continue;
        }

        const FdCallback cb = it->second.cb; // a copy: the watcher may go away while it runs

        cb(mask);
    }
}

void EventLoop::run()
{
    m_thread = std::this_thread::get_id(); // m_stop is not reset here: a stop() before run() still ends it

    std::vector<PollFd> fds;
    std::vector<Id> ids;
    while (!m_stop)
    {
        fds.assign(1, PollFd{});
        fds[0].fd = decltype(fds[0].fd)(m_waker->readFd());
        fds[0].events = POLLIN;
        ids.assign(1, 0);

        for (const auto& [id, watch] : m_watches)
        {
            PollFd entry{};
            entry.fd = decltype(entry.fd)(watch.fd);
            entry.events = short(((watch.events & Read) ? POLLIN : 0) | ((watch.events & Write) ? POLLOUT : 0));

            fds.push_back(entry);
            ids.push_back(id);
        }

        const int n = m_waker->poll(fds.data(), fds.size(), pollTimeoutMs());
        if (n < 0)
        {
            continue; // EINTR; anything else shows up again on the next round
        }

        if (fds[0].revents)
        {
            m_waker->drain();
        }

        runPosted();
        runTimers();

        std::vector<std::pair<Id, int>> ready;

        for (std::size_t i = 1; i < fds.size(); ++i)
        {
            const short revents = fds[i].revents;
            const int mask = ((revents & (POLLIN | POLLHUP | POLLERR)) ? Read : 0) | ((revents & POLLOUT) ? Write : 0);

            ready.emplace_back(ids[i], mask);
        }

        dispatch(ready);
    }

    runPosted(); // what was posted before stop() still runs
    m_thread = std::thread::id{};
    m_stop = false; // consumed: the loop may run again
}

} // namespace updraft::io
