#include "updraft/io/Sleep.h"

namespace updraft::io
{

Sleep::~Sleep()
{
    if (m_timer)
    {
        m_s.cancel(m_timer);
    }
}

void Sleep::await_suspend(std::coroutine_handle<> h)
{
    auto callback = [this, h]
    {
        m_timer = 0;
        h.resume();
    };

    m_timer = m_s.after(m_delay, std::move(callback));
}

} // namespace updraft::io
