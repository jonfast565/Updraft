#include "CurlBackend.h"

namespace updraft::test::httpcases
{

void CurlBackend::runUntil(const std::function<bool()>& done, int ms)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);

    std::function<void()> tick = [&]
    {
        if (done() || std::chrono::steady_clock::now() > end)
        {
            return m_loop.stop();
        }

        m_loop.after(5ms, tick);
    };

    m_loop.post(tick);
    m_loop.run();
}

} // namespace updraft::test::httpcases
