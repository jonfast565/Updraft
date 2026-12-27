// +--------------------------------------------------------------------------------------------------+
// | File:        WholeClicks.h                                                                       |
// | Description: For systems on which one program at a time has the processor until it gives it      |
// |              back.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/InputEvent.h"
#include "updraft/legacy/Export.h"

#include <cstddef>
#include <vector>

namespace updraft::legacy
{

// For systems on which one program at a time has the processor until it gives it back. A program that follows the mouse
// keeps it until the button is up, and the message that lets go of the button would never be read. So a press waits
// here until its release has come, and then all of it is done at once: a click at the same speed, a drag as one
// movement.
class UPDRAFT_LEGACY_EXPORT WholeClicks
{
public:
    std::vector<desk::InputEvent> take(const desk::InputEvent& event); // what can be done now

    bool waiting() const { return !m_held.empty(); }

    static constexpr std::size_t kMost = 400; // of a drag; then only the last place counts

private:
    std::vector<desk::InputEvent> m_held;
};

} // namespace updraft::legacy
