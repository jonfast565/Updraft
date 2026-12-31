#include "PointerFeed.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <utility>

namespace updraft::desk
{

namespace
{

using std::chrono::milliseconds;

constexpr auto kEvery = milliseconds(16);
// after the viewer's last movement the pointer may still be on its way there
constexpr auto kSteering = milliseconds(400);
constexpr double kSamePlace = 0.0015; // of the display: about two pixels

}

void PointerFeed::pointed(Pointer p)
{
    if (p.look)
    {
        m_look = std::move(p.look);
    }

    m_now = { p.visible, p.x, p.y, nullptr };
    m_moved = true;
}

void PointerFeed::steered(double x, double y)
{
    m_told.x = x;
    m_told.y = y;
    m_steered = Clock::now();
}

Clock::time_point PointerFeed::due() const
{
    if (!m_apart)
    {
        return Clock::time_point::max();
    }

    if (m_look || (m_moved && m_now.visible != m_told.visible))
    {
        return m_next;
    }

    return m_moved ? std::max(m_next, m_steered + kSteering) : Clock::time_point::max();
}

PointerFeed::News PointerFeed::take(Clock::time_point now, bool mayTell)
{
    m_next = now + (mayTell ? kEvery : milliseconds(100));

    if (!mayTell)
    {
        return {};
    }

    News news;
    news.look = std::exchange(m_look, nullptr);

    const bool steering = now < m_steered + kSteering;

    const bool moved = !steering && std::hypot(m_now.x - m_told.x, m_now.y - m_told.y) > kSamePlace;
    if (m_moved && (moved || m_now.visible != m_told.visible))
    {
        const Pointer& place = steering ? m_told : m_now;
        const Messages::PointerAt at
        {
            m_now.visible,
            place.x,
            place.y
        };

        news.at = at;
        m_told = { at.visible, at.x, at.y, nullptr };
    }

    if (!steering)
    {
        m_moved = false;
    }

    return news;
}

} // namespace updraft::desk
