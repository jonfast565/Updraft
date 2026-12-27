#include "Arrow.h"

#include "updraft/desk/PointerShape.h"

#include <cstring>

namespace updraft::desk
{

PointerShape Arrow::shape()
{
    PointerShape p;
    p.width = 12;
    p.height = 19;

    for (int y = 0; y < p.height; ++y)
    {
        for (int x = 0; x < p.width; ++x)
        {
            p.argb.push_back(x > y || y > 16 || (y > 11 && x > 6) ? 0
                             : x == 0 || x == y || y == 16        ? 0xFF000000u
                                                                  : 0xFFFFFFFFu);
        }
    }

    return p;
}

} // namespace updraft::desk
