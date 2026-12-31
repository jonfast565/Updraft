// +--------------------------------------------------------------------------------------------------+
// | File:        TypingPace.h                                                                        |
// | Description: When the next typed character may go to a system whose programs look up late which  |
// |              one it was.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"
#include "updraft/desk/InputEvent.h"

#include <chrono>

namespace updraft::desk
{

// When the next typed character may go to a system whose programs look up late which one it was. Windows 11's Notepad
// does: of characters that come at once it reads the last one several times, and Shift just as late, so that real keys
// are no way out. With 16 ms between them one in a thousand was wrong, with 20 none.
class UPDRAFT_DESK_EXPORT TypingPace
{
public:
    static constexpr std::chrono::milliseconds kPause{ 25 };

    Clock::time_point due() const { return m_due; }

    void typed(Clock::time_point now) { m_due = now + kPause; }

private:
    Clock::time_point m_due{};
};

} // namespace updraft::desk
