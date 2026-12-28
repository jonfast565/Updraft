#include "updraft/io/EventLoop.h"

#include <algorithm>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
using PollFd = WSAPOLLFD;

static int pollFds(PollFd* fds, std::size_t n, int timeout)
{
    return WSAPoll(fds, ULONG(n), timeout);
}
#else
#include <cerrno>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
using PollFd = pollfd;

static int pollFds(PollFd* fds, std::size_t n, int timeout)
{
    return ::poll(fds, nfds_t(n), timeout);
}
#endif

namespace updraft::io
{

// Wakes a blocked poll() from another thread: a self-pipe on POSIX, a loopback UDP socket on Windows.
struct EventLoop::Waker
{
    int readFd = -1;
    int writeFd = -1;

    Waker()
    {
#ifdef _WIN32
        WSADATA wsa;

        WSAStartup(MAKEWORD(2, 2), &wsa);

        SOCKET result = ::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        sockaddr_in address{};
        address.sin_family = AF_INET;
        address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int len = sizeof address;

        ::bind(result, reinterpret_cast<sockaddr*>(&address), sizeof address);
        ::getsockname(result, reinterpret_cast<sockaddr*>(&address), &len);
        ::connect(result, reinterpret_cast<sockaddr*>(&address), sizeof address);

        u_long nb = 1;

        ioctlsocket(result, FIONBIO, &nb);
        readFd = writeFd = int(result);
#else
        int fds[2];

        if (::pipe(fds) != 0)
        {
            throw std::runtime_error("cannot create the event loop's wake pipe");
        }

        for (int fd : fds)
        {
            ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
            ::fcntl(fd, F_SETFD, FD_CLOEXEC);
        }

        readFd = fds[0];
        writeFd = fds[1];
#endif
    }

    ~Waker()
    {
#ifdef _WIN32
        ::closesocket(SOCKET(readFd));
        WSACleanup();
#else
        ::close(readFd);
        ::close(writeFd);
#endif
    }

    void wake() const
    {
        const char b = 1;

#ifdef _WIN32
        ::send(SOCKET(writeFd), &b, 1, 0);
#else
        [[maybe_unused]] const auto n = ::write(writeFd, &b, 1); // a full pipe already wakes the loop
#endif
    }

    void drain() const
    {
        char buf[64];

#ifdef _WIN32
        while (::recv(SOCKET(readFd), buf, sizeof buf, 0) > 0)
        {
        }
#else
        while (::read(readFd, buf, sizeof buf) > 0)
        {
        }
#endif
    }
};

EventLoop::EventLoop()
    : m_waker(std::make_unique<Waker>())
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
        fds[0].fd = decltype(fds[0].fd)(m_waker->readFd);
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

        const int n = pollFds(fds.data(), fds.size(), pollTimeoutMs());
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
