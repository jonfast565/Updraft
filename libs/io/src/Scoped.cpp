#include "updraft/io/Scoped.h"

#include <algorithm>

namespace updraft::io
{

ScopedScheduler::~ScopedScheduler()
{
    m_state->alive = false;

    for (TimerId t : m_state->timers)
    {
        m_inner.cancel(t);
    }
}

void ScopedScheduler::post(Callback cb)
{
    m_inner.post(
        [state = m_state, cb = std::move(cb)]
        {
            if (state->alive)
            {
                cb();
            }
        });
}

Scheduler::TimerId ScopedScheduler::after(std::chrono::milliseconds delay, Callback cb)
{
    // the id is only known once after() returns; the callback finds it through this shared slot
    auto id = std::make_shared<TimerId>(0);
    const TimerId t = m_inner.after(delay,
                                    [state = m_state, id, cb = std::move(cb)]
                                    {
                                        if (!state->alive)
                                        {
                                            return;
                                        }

                                        state->timers.erase(*id);
                                        cb();
                                    });
    *id = t;
    m_state->timers.insert(t);
    return t;
}

void ScopedScheduler::cancel(TimerId timer)
{
    if (m_state->timers.erase(timer))
    {
        m_inner.cancel(timer);
    }
}

ScopedHttpClient::~ScopedHttpClient()
{
    for (const auto& w : m_calls)
    {
        if (const auto call = w.lock())
        {
            call->abort();
        }
    }
}

std::shared_ptr<HttpCall> ScopedHttpClient::send(HttpRequest request, Handlers handlers)
{
    std::erase_if(m_calls,
                  [](const std::weak_ptr<HttpCall>& w)
                  {
                      return w.expired();
                  });
    auto call = m_inner.send(std::move(request), std::move(handlers));

    if (call)
    {
        m_calls.push_back(call);
    }

    return call;
}

} // namespace updraft::io
