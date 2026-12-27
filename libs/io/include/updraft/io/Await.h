#pragma once
#include "updraft/io/Export.h"
#include "updraft/io/Http.h"
#include "updraft/io/Scheduler.h"

#include <chrono>
#include <coroutine>
#include <memory>
#include <optional>

namespace updraft::io
{

// co_await Sleep(scheduler, 500ms): resumes from the scheduler after the delay. Destroyed while waiting (its
// coroutine was destroyed), it cancels the timer.
class UPDRAFT_IO_EXPORT Sleep
{
public:
    Sleep(Scheduler& s, std::chrono::milliseconds delay)
        : m_s(s),
          m_delay(delay)
    {}

    ~Sleep();
    Sleep(const Sleep&) = delete;
    Sleep& operator=(const Sleep&) = delete;

    bool await_ready() const noexcept { return false; }

    void await_suspend(std::coroutine_handle<> h);

    void await_resume() const noexcept {}

private:
    Scheduler& m_s;
    std::chrono::milliseconds m_delay;
    Scheduler::TimerId m_timer = 0;
};

// The whole of one HTTP exchange, as co_await Fetch gives it.
struct UPDRAFT_IO_EXPORT FetchResult
{
    HttpResponse response;
    std::string body;
    std::optional<base::Error> error; // transport failure or a body over the cap; an HTTP status is not an error

    bool ok() const { return !error; }
};

// co_await Fetch(client, scheduler, request): sends the request and resumes with the response and its body (at most
// `maxBody` bytes, else a TooLarge error). Redirects are not followed (see HttpClient). The coroutine resumes from
// the scheduler, never inside the backend's callback. Destroyed while waiting, it aborts the call and drops a
// resume that was already posted.
class UPDRAFT_IO_EXPORT Fetch
{
public:
    static constexpr std::size_t kDefaultMaxBody = std::size_t(64) << 20;

    Fetch(HttpClient& client, Scheduler& s, HttpRequest request, std::size_t maxBody = kDefaultMaxBody)
        : m_client(client),
          m_s(s),
          m_request(std::move(request)),
          m_maxBody(maxBody)
    {}

    ~Fetch();
    Fetch(const Fetch&) = delete;
    Fetch& operator=(const Fetch&) = delete;

    bool await_ready() const noexcept { return false; }

    void await_suspend(std::coroutine_handle<> h);
    FetchResult await_resume();

private:
    struct State;
    HttpClient& m_client;
    Scheduler& m_s;
    HttpRequest m_request;
    std::size_t m_maxBody;
    std::shared_ptr<State> m_state;
    std::shared_ptr<HttpCall> m_call;
};

} // namespace updraft::io
