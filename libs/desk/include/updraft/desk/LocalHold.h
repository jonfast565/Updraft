// +--------------------------------------------------------------------------------------------------+
// | File:        LocalHold.h                                                                         |
// | Description: What the person's own mouse and keyboard do while somebody else controls the        |
// |              desktop: nothing, except that pressing Escape three times gives them back at once.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Frame.h"

#include <cstdint>
#include <mutex>
#include <set>

namespace updraft::desk
{

// What the person's own mouse and keyboard do while somebody else controls the desktop: nothing, except that pressing
// Escape three times gives them back at once. Every backend asks this about each event, so the way out is the same
// everywhere. It lapses by itself when it is not renewed: a session that hangs locks nobody out.
class UPDRAFT_DESK_EXPORT LocalHold
{
public:
    static constexpr std::chrono::seconds kLapse{ 5 };
    static constexpr std::chrono::seconds kOutWithin{ 2 };
    static constexpr int kOutPresses = 3;
    static constexpr std::uint32_t kButtons = 0x10000; // a button's code, beside those of keys
    enum class Answer
    {
        Passes,
        Swallowed,
        Out
    }; // Out: swallowed, and the person wants the session to end (said once)

    void set(bool on,
             Clock::time_point now = Clock::now()); // `true` again renews it; after a way out only `false` starts anew
    bool on(Clock::time_point now = Clock::now()) const;
    Answer key(std::uint32_t code, bool escape, bool down, Clock::time_point now = Clock::now());

    Answer button(std::uint32_t code, bool down, Clock::time_point now = Clock::now())
    {
        return key(kButtons + code, false, down, now);
    }

    Answer other(Clock::time_point now = Clock::now()) const
    {
        return on(now) ? Answer::Swallowed : Answer::Passes;
    } // moves, the wheel

    Clock::time_point since() const; // when it began; the epoch while it is off

private:
    bool held(Clock::time_point now) const { return m_until > now; }

    mutable std::mutex m_lock;
    Clock::time_point m_until{};
    Clock::time_point m_since{};
    Clock::time_point m_firstEscape{};
    std::set<std::uint32_t>
        m_swallowed; // pressed while it was on: their release goes nowhere either, whenever it comes
    int m_escapes = 0;
    bool m_out = false;
};

} // namespace updraft::desk
