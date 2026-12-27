// +--------------------------------------------------------------------------------------------------+
// | File:        TestPaint.h                                                                         |
// | Description: Fills rectangles of a made-up picture for the desktop that tests use.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Picture.h"
#include "updraft/desk/Rect.h"

#include <cstring>

namespace updraft::desk
{

class TestPaint
{
public:
    static void fill(Picture& p, Rect r, std::uint32_t colour);
};

} // namespace updraft::desk
