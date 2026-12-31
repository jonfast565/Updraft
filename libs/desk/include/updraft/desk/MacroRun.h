// +--------------------------------------------------------------------------------------------------+
// | File:        MacroRun.h                                                                          |
// | Description: A macro sent as a command: gets the desktop ready, plays, and lets go, on a thread  |
// |              of its own.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"
#include "updraft/desk/Desktop.h"
#include "updraft/desk/MacroPlayer.h"
#include "updraft/fleet/Macro.h"

#include <functional>
#include <string>

namespace updraft::desk
{

// A macro sent as a command: gets the desktop ready, plays, and lets go, on a thread of its own.
class UPDRAFT_DESK_EXPORT MacroRun
{
public:
    // `ended` comes once, on the run's thread, unless the run is destroyed first.
    // `longest`: from start(), the system's own questions included.
    MacroRun(Desktop& desktop, fleet::Macro macro, std::chrono::milliseconds longest, MacroPlayer::ProgressFn progress,
             std::function<void(const MacroPlayer::Progress&)> ended);
    ~MacroRun();
    void start();
    void end(const std::string& reason);

    void resume() { m_player.resume(); }

private:
    void run();
    Desktop& m_desktop;
    fleet::Macro m_macro;
    std::function<void(const MacroPlayer::Progress&)> m_ended;
    MacroPlayer m_player;
    std::chrono::milliseconds m_longest;
    Clock::time_point m_started{};
    base::ThreadHandle m_thread;
};

} // namespace updraft::desk
