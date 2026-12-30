// +--------------------------------------------------------------------------------------------------+
// | File:        Box.h                                                                               |
// | Description: A place in a window in OS units, from its top left corner downwards.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::riscos
{

// A place in a window in OS units, from its top left corner downwards.
struct Box
{
    int x = 0;
    int y = 0;
    int wide = 0;
    int high = 0;

    bool operator==(const Box&) const = default;
};

} // namespace updraft::riscos
