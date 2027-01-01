// +--------------------------------------------------------------------------------------------------+
// | File:        ControlTurn.h                                                                       |
// | Description: Who has the mouse and keyboard in a session.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "InputCount.h"
#include "TurnHost.h"
#include "updraft/desk/Desktop.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <set>
#include <string>

namespace updraft::desk
{

// Who has the mouse and keyboard in a session. It begins with the viewer only watching; where they may, they take
// control and give it back as often as they like. Input counts in between and at no other time, and the person's own
// is held only then.
class ControlTurn
{
public:
    struct Options
    {
        bool allowed = false;
        std::string whyNot; // when it isn't
        bool hold = false;  // the person's own mouse and keyboard do nothing meanwhile (Desktop::holdLocal)
        std::function<void()> attention; // HostSession::Options::attention
    };

    ControlTurn(Desktop& desktop, TurnHost& host, Options options)
        : m_desktop(desktop),
          m_host(host),
          m_opt(std::move(options))
    {}

    ControlTurn(const ControlTurn&) = delete;
    ControlTurn& operator=(const ControlTurn&) = delete;

    void refuse(const std::string& why); // before the viewer is there: the system doesn't let us

    bool allowed() const { return m_opt.allowed; }

    const std::string& whyNot() const { return m_opt.whyNot; }

    bool taken() const { return m_taken; }

    int seconds() const;      // how long in all
    InputCount count() const; // of what reached the desktop

    // On the link's thread.
    void take(bool on);
    void input(const InputEvent& e);

    void wishHold(bool on) { m_holdWish = on; } // the viewer's

    // On the session's thread.
    bool changed() { return m_changed.exchange(false); } // hold() is to be called at once

    void hold(bool viewerThere); // as long as somebody controls it and is there

private:
    bool attends(const InputEvent& e); // it was the last key of Ctrl+Alt+Del, and the system has been asked

    Desktop& m_desktop;
    TurnHost& m_host;
    Options m_opt;
    std::atomic<bool> m_taken{ false };
    std::atomic<bool> m_holdWish{ true };
    std::atomic<bool> m_changed{ false };
    bool m_toldWatching = false;           // the link's thread, as the next
    std::set<std::uint16_t> m_down;        // which keys are held, for attends()
    LocalInput m_holds = LocalInput::Free; // the session's thread, as the next
    bool m_holding = false;
    mutable std::mutex m_lock; // the rest
    InputCount m_count;
    Clock::time_point m_since{};
    std::chrono::milliseconds m_before{ 0 }; // earlier turns
};

} // namespace updraft::desk
