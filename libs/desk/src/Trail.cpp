#include "updraft/desk/Trail.h"

#include <algorithm>
#include <cmath>

namespace updraft::desk
{

std::pair<int, int> Trail::stepTo(double x, double y)
{
    const auto part = [](double v)
    {
        return int(std::clamp(v, 0.0, 1.0) * kMost + 0.5);
    };

    const int nx = part(x);
    const int ny = part(y);

    return { nx - std::exchange(m_x, nx), ny - std::exchange(m_y, ny) };
}

std::optional<InputEvent> Trail::follow(int display, std::pair<int, int> step)
{
    m_x += step.first;
    m_y += step.second;

    if (m_x < 0 || m_y < 0 || m_x > kMost || m_y > kMost)
    {
        return std::nullopt;
    }

    return InputEvent::move(display, double(m_x) / kMost, double(m_y) / kMost);
}

} // namespace updraft::desk
