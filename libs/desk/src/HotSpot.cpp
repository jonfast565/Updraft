#include "HotSpot.h"

#include "updraft/desk/Image.h"

#include <cstddef>

namespace updraft::desk
{

// An arrow and a pointing hand point with their topmost pixel.
void HotSpot::see(const Image& pointer)
{
    m_x = m_y = 0;
    m_width = pointer.width();
    m_height = pointer.height();

    for (int y = 0; y < m_height; ++y)
    {
        const int x = firstVisible(pointer.pixels() + std::ptrdiff_t(y) * pointer.stride(), m_width);

        if (x == m_width)
        {
            continue;
        }

        m_x = x;
        m_y = y;
        return;
    }
}

int HotSpot::firstVisible(const std::uint8_t* row, int width)
{
    int x = 0;

    while (x < width && row[x * 4 + 3] < 128)
    {
        ++x;
    }

    return x;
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
