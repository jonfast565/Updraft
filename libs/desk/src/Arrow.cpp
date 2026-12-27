#include "Arrow.h"

#include "updraft/desk/PointerShape.h"

#include <cstring>

namespace updraft::desk
{

PointerShape Arrow::shape()
{
    PointerShape shape;
    shape.width = 12;
    shape.height = 19;

    for (int y = 0; y < shape.height; ++y)
    {
        for (int x = 0; x < shape.width; ++x)
        {
            shape.argb.push_back(x > y || y > 16 || (y > 11 && x > 6) ? 0
                                 : x == 0 || x == y || y == 16        ? 0xFF000000u
                                                                      : 0xFFFFFFFFu);
        }
    }

    return shape;
}

} // namespace updraft::desk
