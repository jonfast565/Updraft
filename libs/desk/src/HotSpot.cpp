#include "HotSpot.h"

#include "updraft/desk/Image.h"

#include <cstddef>

namespace updraft::desk
{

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
    const int hx = x - left;
    const int hy = y - top;

    if (hx < 0 || hy < 0 || hx >= m_width || hy >= m_height || (hx == m_x && hy == m_y))
    {
        return false; // elsewhere: somebody moved it since
    }

    m_x = hx;
    m_y = hy;
    return true;
}

} // namespace updraft::desk
