// +--------------------------------------------------------------------------------------------------+
// | File:        MacroTimeline.h                                                                     |
// | Description: A macro as single pieces of input with the moment each is due.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/InputEvent.h"
#include "updraft/fleet/Macro.h"

#include <optional>
#include <utility>
#include <vector>

namespace updraft::desk
{

// A macro as single pieces of input with the moment each is due.
class UPDRAFT_DESK_EXPORT MacroTimeline
{
public:
    struct Entry
    {
        int atMs = 0;
        int step = 0;
        InputEvent event;
    };

    using Point = std::pair<double, double>;
    static constexpr int kMoveEveryMs = 8;
    // One pass. `from`: where the pointer is, when known; without it the first timed move arrives at its end at once.
    static std::vector<Entry> expand(const fleet::Macro& m, std::optional<Point> from = std::nullopt);
    static std::optional<Point> endsAt(const fleet::Macro& m); // where one pass leaves the pointer
};

} // namespace updraft::desk
