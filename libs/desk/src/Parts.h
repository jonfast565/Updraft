// +--------------------------------------------------------------------------------------------------+
// | File:        Parts.h                                                                             |
// | Description: The moving parts: a window crossing the screen, a block of scrolling "text" and a   |
// |              small clock.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Rect.h"

#include <cstring>

namespace updraft::desk
{

// The moving parts: a window crossing the screen, a block of scrolling "text" and a small clock.
struct Parts
{
    int w;
    int h;

    Rect window(int frame) const { return { w / 10 + frame * w / 160, h / 6 + frame * h / 240, w * 2 / 5, h * 2 / 5 }; }

    Rect text() const { return { w * 11 / 20, h / 8, w * 2 / 5, h / 2 }; }

    Rect clock() const { return { w - 200, h - 60, 180, 40 }; }
};

} // namespace updraft::desk
