// +--------------------------------------------------------------------------------------------------+
// | File:        Fetch.h                                                                             |
// | Description: co_await Fetch(client, scheduler, request): sends the request and resumes with the  |
// |              response and its body (at most `maxBody` bytes, else a TooLarge error).             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Export.h"
#include "updraft/io/FetchResult.h"
#include "updraft/io/HttpCall.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/HttpRequest.h"
#include "updraft/io/Scheduler.h"

#include <coroutine>
#include <memory>

namespace updraft::io
{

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
