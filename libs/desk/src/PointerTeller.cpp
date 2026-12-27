#include "PointerTeller.h"

#include <algorithm>
#include <utility>

namespace updraft::desk
{

void PointerTeller::tell(bool visible, int x, int y, int width, int height, std::shared_ptr<const Pointer::Look> look)
{
    const auto part = [](int at, int size)
    {
        return std::clamp(double(at) / std::max(1, size - 1), 0.0, 1.0);
    };

    Pointer now
    {
        visible,
        part(x, width),
        part(y, height),
        std::move(look)
    };

    if (!visible)
    {
        now.x = m_told.x, now.y = m_told.y; // where it is hidden is nobody's concern
    }

    const bool same = !m_first && !now.look && now.visible == m_told.visible && now.x == m_told.x && now.y == m_told.y;
    if (same || !m_sink)
    {
        return;
    }

    m_first = false;
    m_told = { now.visible, now.x, now.y, nullptr };
    m_sink(std::move(now));
}

// An arrow and a pointing hand point with their topmost pixel.
void HotSpot::see(const Image& p)
{
    m_x = m_y = 0;
    m_width = p.width();
    m_height = p.height();

    for (int y = 0; y < m_height; ++y)
    {
        const std::uint8_t* row = p.pixels() + std::ptrdiff_t(y) * p.stride();
        for (int x = 0; x < m_width; ++x)
        {
            if (row[x * 4 + 3] < 128)
            {
                continue;
            }

            m_x = x;
            m_y = y;
            return;
        }
    }
}

bool HotSpot::put(int x, int y, int left, int top)
{
    const int hx = x - left, hy = y - top;

    if (hx < 0 || hy < 0 || hx >= m_width || hy >= m_height || (hx == m_x && hy == m_y))
    {
        return false; // elsewhere: somebody moved it since
    }

    m_x = hx;
    m_y = hy;
    return true;
}

} // namespace updraft::desk
