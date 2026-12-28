#include "updraft/io/Fetch.h"

#include "updraft/io/FetchResult.h"

#include <utility>

namespace updraft::io
{

// Shared with the call's handlers, which can outlive the awaiter only until its destructor aborts the call; the
// posted resume holds it too, and finds `waiting` empty when the coroutine is gone.
struct Fetch::State
{
    std::coroutine_handle<> waiting;
    FetchResult result;
    bool finished = false;
    bool tooLarge = false;
};

Fetch::~Fetch()
{
    if (!m_state)
    {
        return;
    }

    m_state->waiting = {};

    if (m_call && !m_state->finished)
    {
        m_call->abort();
    }
}

void Fetch::await_suspend(std::coroutine_handle<> h)
{
    m_state = std::make_shared<State>();
    m_state->waiting = h;

    HttpClient::Handlers hs;
    const std::shared_ptr<State> st = m_state;
    const std::size_t cap = m_maxBody;

    hs.onResponse = [st](const HttpResponse& r)
    {
        st->result.response = r;
        return true;
    };

    hs.onData = [st, cap](std::string_view chunk)
    {
        if (st->result.body.size() + chunk.size() > cap)
        {
            st->tooLarge = true;
            return false;
        }

        st->result.body.append(chunk);
        return true;
    };

    Scheduler* scheduler = &m_s;

    hs.onDone = [st, scheduler, cap](const base::Error* e)
    {
        st->finished = true;

        if (st->tooLarge)
        {
            st->result.error = base::Error(base::Error::Kind::TooLarge,
                                           "the response is larger than " + std::to_string(cap) + " bytes");
        }
        else if (e)
        {
            st->result.error = *e;
        }

        auto path = [st]
        {
            if (st->waiting)
            {
                std::exchange(st->waiting, {}).resume();
            }
        };

        scheduler->post(std::move(path));
    };

    m_call = m_client.send(m_request, std::move(hs));
}

FetchResult Fetch::await_resume()
{
    m_call.reset();
    return std::move(m_state->result);
}

} // namespace updraft::io
