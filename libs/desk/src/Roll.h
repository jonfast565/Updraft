// +--------------------------------------------------------------------------------------------------+
// | File:        Roll.h                                                                              |
// | Description: A rolling hash over a run of pixels, to find where a part of the screen has moved.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Base.h"
#include "MoveFinderRow.h"

#include <cstring>

namespace updraft::desk
{

struct Roll : Base
{
    static constexpr int kRun = 48; // pixels in a run: a few letters, as two of them are found all over a page

    static constexpr std::uint64_t kOut = power(kRun);
    std::uint64_t h = 0;

    void in(std::uint64_t c) { h = h * kBase + c; }

    void shift(std::uint64_t in, std::uint64_t out) { h = h * kBase + in - out * kOut; }

    static std::uint64_t of(const MoveFinderRow& r, int x);
};

} // namespace updraft::desk
