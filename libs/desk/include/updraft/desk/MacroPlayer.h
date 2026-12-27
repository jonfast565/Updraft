// +--------------------------------------------------------------------------------------------------+
// | File:        MacroPlayer.h                                                                       |
// | Description: Plays a macro into a Desktop on the calling thread.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Desktop.h"
#include "updraft/desk/MacroTimeline.h"
#include "updraft/fleet/Macro.h"

#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

namespace updraft::desk
{

// Plays a macro into a Desktop on the calling thread. It can be stopped between any two pieces of input, and whatever
// it holds down is released however it ends. When the person uses their own mouse or keyboard it lets go and waits for
// resume(), then gives up.
class UPDRAFT_DESK_EXPORT MacroPlayer
{
public:
    struct Progress
    {
        bool running = false;
        bool paused = false;
        // of all passes
        int steps = 0;
        int of = 0;
        int characters = 0;
        int keys = 0;
        int clicks = 0;
        std::string reason; // at the end: done, interrupted, locked, expired, input, or what stop() was given
    };

    using ProgressFn = std::function<void(const Progress&)>;

    explicit MacroPlayer(Desktop& desktop, ProgressFn progress = {})
        : m_desktop(desktop),
          m_progress(std::move(progress))
    {}

    void setLimit(std::chrono::milliseconds longest)
    {
        m_longest = longest;
    } // pauses included; then it ends as "expired"

    void setPauseLimit(std::chrono::milliseconds limit) { m_pauseLimit = limit; }

    Progress play(const fleet::Macro& macro);
    void stop(std::string reason); // any thread; also before play()
    void resume();                 // any thread

private:
    using Lock = std::unique_lock<std::mutex>;
    bool playEntries(const std::vector<MacroTimeline::Entry>& entries, int stepsBefore); // false: stopped
    bool waitUntil(Clock::time_point due);                                               // false: stopped (m_reason)
    bool mayGoOn(); // the time is not up and the screen is this person's
    bool personIsActive();
    bool pause(); // false: stopped or not resumed in time
    bool send(const MacroTimeline::Entry& e);
    void end(std::string reason);
    void report();

    Desktop& m_desktop;
    ProgressFn m_progress;
    // 0 = no limit
    std::chrono::milliseconds m_pauseLimit = std::chrono::seconds(30);
    std::chrono::milliseconds m_longest{ 0 };
    Clock::time_point m_until = Clock::time_point::max();
    std::mutex m_lock;
    std::condition_variable m_wake;
    bool m_resume = false;
    std::string m_reason; // why it stops; empty while it plays
    Progress m_state;
    std::vector<InputEvent> m_down; // what it holds, to press again after a pause
    Clock::time_point m_base{};
    Clock::time_point m_ignoreBefore{};
};

} // namespace updraft::desk
