// +--------------------------------------------------------------------------------------------------+
// | File:        Rect.h                                                                              |
// | Description: A rectangle of pixels on a screen or picture.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"

namespace updraft::desk
{

struct UPDRAFT_DESK_EXPORT Rect
{
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    bool empty() const { return width <= 0 || height <= 0; }

    Rect clipped(int w, int h) const;
};

} // namespace updraft::desk
