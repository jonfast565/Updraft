#include "updraft/base/ProgressClock.h"

#include "updraft/base/ProgressText.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#ifdef _WIN32
#include <io.h>
#include <windows.h>
#else
#include <sys/ioctl.h>
#include <unistd.h>
#endif

namespace updraft::base
{

namespace
{

constexpr std::int64_t kMinElapsedMs = 1500; // before this, or before kMinFraction, an estimate is noise
constexpr double kMinFraction = 0.03;

}

ProgressClock::Now ProgressClock::steadyNow()
{
    return []
    {
        static const auto start = std::chrono::steady_clock::now();

        return std::int64_t(
            std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
    };
}

ProgressClock::ProgressClock(Now now)
    : m_now(now ? std::move(now) : steadyNow())
{
    restart();
}

void ProgressClock::restart()
{
    m_start = m_now();
    m_fraction = 0;
    m_total = -1;
}

void ProgressClock::seedTotalSeconds(double s)
{
    m_seed = s > 0 ? s : -1;
}

std::int64_t ProgressClock::elapsedMs() const
{
    return std::max<std::int64_t>(0, m_now() - m_start);
}

double ProgressClock::update(double f)
{
    if (!std::isfinite(f))
    {
        return m_fraction;
    }

    m_fraction = std::max(m_fraction, std::clamp(f, 0.0, 1.0));

    const std::int64_t ms = elapsedMs();
    if (ms >= kMinElapsedMs && m_fraction >= kMinFraction)
    {
        // the average rate over the whole run: steady through bursts, and a stall raises it as it should
        double total = (double(ms) / 1000.0) / m_fraction;

        if (m_seed > 0)
        {
            total = m_fraction * total + (1 - m_fraction) * m_seed; // trust the seed less as we go
        }

        m_total = total;
    }

    return m_fraction;
}

double ProgressClock::remainingSeconds() const
{
    if (m_fraction >= 1)
    {
        return 0;
    }

    const double elapsed = double(elapsedMs()) / 1000.0;
    double total = m_total;

    if (total < 0 && m_seed > 0)
    {
        total = m_seed < elapsed ? -1 : m_seed; // already slower than earlier runs: no guess
    }

    if (total < 0)
    {
        return -1;
    }

    return std::max(0.0, total - elapsed);
}

std::string ProgressClock::timeText() const
{
    const std::string elapsed = ProgressText::duration(double(elapsedMs()) / 1000.0) + " elapsed";

    if (m_fraction >= 1)
    {
        return elapsed;
    }

    const double left = remainingSeconds();

    if (left < 0)
    {
        return elapsed;
    }

    if (left < 1)
    {
        return m_fraction >= 0.9 ? elapsed + " · almost done" : elapsed; // not at 60% on a guess
    }

    return elapsed + " · about " + ProgressText::duration(left) + " left";
}

} // namespace updraft::base
