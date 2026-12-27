#include "PointerTeller.h"

#include <algorithm>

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

} // namespace updraft::desk
