#pragma once
#include "updraft/desk/Desktop.h"
#include "updraft/fleet/Macro.h"

#include <condition_variable>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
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

// Plays a macro into a Desktop on the calling thread. It can be stopped between any two pieces of input, and whatever
// it holds down is released however it ends. When the person uses their own mouse or keyboard it lets go and waits for
// resume(), then gives up.
class UPDRAFT_DESK_EXPORT MacroPlayer
{
public:
    struct Progress
    {
        bool running = false, paused = false;
        int steps = 0, of = 0; // of all passes
        int characters = 0, keys = 0, clicks = 0;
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

    Progress play(const fleet::Macro& m);
    void stop(std::string reason); // any thread; also before play()
    void resume();                 // any thread

private:
    using Lock = std::unique_lock<std::mutex>;
    bool waitUntil(Clock::time_point due); // false: stopped (m_reason)
    bool mayGoOn();                        // the time is not up and the screen is this person's
    bool personIsActive();
    bool pause(); // false: stopped or not resumed in time
    bool send(const MacroTimeline::Entry& e);
    void end(std::string reason);
    void report();

    Desktop& m_desktop;
    ProgressFn m_progress;
    std::chrono::milliseconds m_pauseLimit = std::chrono::seconds(30), m_longest{ 0 }; // 0 = no limit
    Clock::time_point m_until = Clock::time_point::max();
    std::mutex m_lock;
    std::condition_variable m_wake;
    bool m_resume = false;
    std::string m_reason; // why it stops; empty while it plays
    Progress m_state;
    std::vector<InputEvent> m_down; // what it holds, to press again after a pause
    Clock::time_point m_base{}, m_ignoreBefore{};
};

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
    std::thread m_thread;
};

} // namespace updraft::desk
