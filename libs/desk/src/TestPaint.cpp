#include "TestPaint.h"

#include "updraft/desk/Picture.h"
#include "updraft/desk/Rect.h"

#include <algorithm>
#include <cstring>

namespace updraft::desk
{

void TestPaint::fill(Picture& p, Rect r, std::uint32_t colour)
{
    r = r.clipped(p.width(), p.height());

    for (int y = r.y; y < r.y + r.height; ++y)
    {
        auto* row = reinterpret_cast<std::uint32_t*>(p.data() + std::ptrdiff_t(y) * p.stride());

        std::fill(row + r.x, row + r.x + r.width, colour);
    }
}

} // namespace updraft::desk
