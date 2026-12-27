#include "updraft/desk/Pacer.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace updraft::desk
{

namespace
{

using std::chrono::milliseconds;

struct Step
{
    int bitrate;
    double scale;
    int fps;
};

// Bitrate first, then size, then rate.
constexpr Step kSteps[] =
{
    {
        16'000'000,
        1,
        60
    },
    {
        10'000'000,
        1,
        60
    },
    {
        6'000'000,
        1,
        60
    },
    {
        3'000'000,
        1,
        60
    },
    {
        3'000'000,
        1,
        60
    },
    {
        2'500'000,
        0.75,
        60
    },
    {
        2'000'000,
        0.5,
        60
    },
    {
        1'500'000,
        0.5,
        30
    },
    {
        1'000'000,
        0.5,
        15
    }
};

double ms(Clock::duration d)
{
    return std::chrono::duration<double, std::milli>(d).count();
}

} // namespace

Pacer::Quality Pacer::quality() const
{
    static_assert(std::size(kSteps) == kLastStep + 1);
    const Step& s = kSteps[m_level];
    return { s.bitrate, s.scale, std::min(s.fps, m_maxFps) };
}

// Frames keep to a schedule, not to a gap: one that came late does not push back those after it, so jitter in the
// capture or in the system's timers costs no frames. A schedule more than a frame behind starts afresh.
void Pacer::began(Clock::time_point now)
{
    const auto every = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / quality().fps));
    m_due = std::max(m_due + every, now - every / 2);
}

// As many frames as fit in the best round trip, and two more, so a long but fast link still shows every frame.
std::size_t Pacer::window() const
{
    return std::size_t(std::clamp(int(std::ceil(m_best * quality().fps / 1000)) + 2, 2, 20));
}

void Pacer::sent(std::uint32_t frame, Clock::time_point now)
{
    m_waiting.push_back({ frame, now });
}

void Pacer::acknowledged(std::uint32_t frame, Clock::time_point now)
{
    const auto it = std::find_if(m_waiting.begin(), m_waiting.end(),
                                 [&](const Sent& s)
                                 {
                                     return s.frame == frame;
                                 });

    if (it == m_waiting.end())
    {
        return;
    }

    const double took = ms(now - it->at);
    m_waiting.erase(m_waiting.begin(), it + 1);
    measured(took, now);
}

void Pacer::measured(double took, Clock::time_point now)
{
    m_smooth = m_smooth == 0 ? took : m_smooth * 0.85 + took * 0.15;
    m_best = m_best == 0 ? took : std::min(took, m_best * 1.002); // forgets slowly, for a route that changed

    const bool late = m_smooth > std::max(m_best * 2.5, m_best + 50);
    if (late)
    {
        return slower(now);
    }

    if (m_smooth > std::max(m_best * 1.5, m_best + 20))
    {
        m_goodSince = now;
        return;
    }

    if (m_goodSince == Clock::time_point{})
    {
        m_goodSince = now;
    }

    if (m_level == m_first || now - m_goodSince < milliseconds(4000) || now - m_changed < milliseconds(4000))
    {
        return;
    }

    --m_level;
    m_changed = m_goodSince = now;
}

void Pacer::check(Clock::time_point now)
{
    if (!m_waiting.empty() && now - m_waiting.front().at > milliseconds(500))
    {
        slower(now);
    }
}

void Pacer::slower(Clock::time_point now)
{
    m_goodSince = now;

    if (m_level == kLastStep || now - m_changed < milliseconds(700))
    {
        return; // let the last step show its effect
    }

    ++m_level;
    m_changed = now;
}

} // namespace updraft::desk
