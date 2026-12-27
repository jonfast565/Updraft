// +--------------------------------------------------------------------------------------------------+
// | File:        Frame.h                                                                             |
// | Description: One captured picture of a display, the pointer drawn in unless it is told of apart. |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"
#include "updraft/desk/Pointer.h"
#include "updraft/desk/Rect.h"

#include <chrono>
#include <vector>

namespace updraft::desk
{

using Clock = std::chrono::steady_clock;

// One captured picture of a display, the pointer drawn in unless it is told of apart.
struct Frame
{
    ImagePtr image;
    std::vector<Rect> dirty; // what changed since the frame before; empty = it may be anything
    Clock::time_point captured{};
};

} // namespace updraft::desk
