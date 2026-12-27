#pragma once
#include "updraft/io/Export.h"
#include "updraft/io/Http.h"
#include "updraft/io/Scheduler.h"

#include <atomic>
#include <memory>
#include <set>
#include <vector>

namespace updraft::io
{

// A Scheduler that hands work to another one, and drops all of it when destroyed: pending timers are cancelled and
// posts not yet run become no-ops. An object that is given a shared scheduler keeps one of these as its first member,
// so nothing it scheduled runs after it is gone. post() may be called from any thread, like the inner scheduler's.
class UPDRAFT_IO_EXPORT ScopedScheduler : public Scheduler
{
public:
    explicit ScopedScheduler(Scheduler& inner)
        : m_inner(inner),
          m_state(std::make_shared<State>())
    {}

    ~ScopedScheduler() override;
    ScopedScheduler(const ScopedScheduler&) = delete;
    ScopedScheduler& operator=(const ScopedScheduler&) = delete;
    void post(Callback cb) override;
    TimerId after(std::chrono::milliseconds delay, Callback cb) override;
    void cancel(TimerId timer) override;

private:
    struct State
    {
        std::atomic<bool> alive{ true };
        std::set<TimerId> timers; // the scheduler's thread only
    };

    Scheduler& m_inner;
    std::shared_ptr<State> m_state;
};

// An HttpClient that sends through another one and aborts, when destroyed, every call it started that is still in
// flight: no handler of its owner runs afterwards. Same threading as the inner client.
class UPDRAFT_IO_EXPORT ScopedHttpClient : public HttpClient
{
public:
    explicit ScopedHttpClient(HttpClient& inner)
        : m_inner(inner)
    {}

    ~ScopedHttpClient() override;
    ScopedHttpClient(const ScopedHttpClient&) = delete;
    ScopedHttpClient& operator=(const ScopedHttpClient&) = delete;
    std::shared_ptr<HttpCall> send(HttpRequest request, Handlers handlers) override;

private:
    HttpClient& m_inner;
    std::vector<std::weak_ptr<HttpCall>> m_calls;
};

} // namespace updraft::io
