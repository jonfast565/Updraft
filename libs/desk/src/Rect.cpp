#include "updraft/desk/Rect.h"

#include <algorithm>
#include <cstdint>

namespace updraft::desk
{

Rect Rect::clipped(int w, int h) const
{
    const int left = std::clamp(x, 0, w);
    const int top = std::clamp(y, 0, h);
    const int right = int(std::clamp<std::int64_t>(std::int64_t(x) + width, 0, w));
    const int bottom = int(std::clamp<std::int64_t>(std::int64_t(y) + height, 0, h));

    return { left, top, right - left, bottom - top };
}

} // namespace updraft::desk
