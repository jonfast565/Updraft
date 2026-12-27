// +--------------------------------------------------------------------------------------------------+
// | File:        Trail.h                                                                             |
// | Description: Where the mouse was last, on each side: Moves holds only the differences.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/InputEvent.h"

#include <optional>
#include <utility>

namespace updraft::desk
{

// Where the mouse was last, on each side: Moves holds only the differences.
class UPDRAFT_DESK_EXPORT Trail
{
public:
    std::pair<int, int> stepTo(double x, double y);
    std::optional<InputEvent> follow(int display, std::pair<int, int> step); // nothing: it leads off the display

private:
    static constexpr int kMost = 65535;
    int m_x = 0;
    int m_y = 0;
};

} // namespace updraft::desk
