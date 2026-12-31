// +--------------------------------------------------------------------------------------------------+
// | File:        SessionMacro.h                                                                      |
// | Description: The macro that the viewer plays in a session: one at a time, on a thread of its     |
// |              own.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"
#include "updraft/desk/Desktop.h"
#include "updraft/desk/MacroPlayer.h"
#include "updraft/fleet/Macro.h"

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

namespace updraft::desk
{

// The macro that the viewer plays in a session: one at a time, on a thread of its own. Whatever ends the session stops
// it at once.
class SessionMacro
{
public:
    using Progress = MacroPlayer::Progress;

    struct Host
    {
        std::mutex& lock;                           // the session's
        std::function<bool()> over;                 // the session has its reason to end; asked with the lock held
        std::function<void(const Progress&)> count; // what a macro typed and clicked, for the summary
        std::function<void(const Progress&)> tell;
    };

    SessionMacro(Desktop& desktop, Host host)
        : m_desktop(desktop),
          m_host(std::move(host))
    {}

    SessionMacro(const SessionMacro&) = delete;
    SessionMacro& operator=(const SessionMacro&) = delete;

    bool running() const { return m_running; }

    bool paused() const { return m_paused; } // it waits for the person there, who needs the mouse to go on

    void play(fleet::Macro macro); // in place of the last one
    void resume();
    void signal(const std::string& reason); // stops it without waiting
    void stop(const std::string& reason);   // and waits until it is over

private:
    void tell(const Progress& p);
    void run(MacroPlayer& player, const fleet::Macro& macro);

    Desktop& m_desktop;
    Host m_host;
    std::mutex m_lock;
    std::shared_ptr<MacroPlayer> m_player; // changed under m_lock and m_playerLock, so either is enough to read it
    std::mutex m_playerLock;               // held only for a moment: the end may come from the macro's own thread
    base::ThreadHandle m_thread;
    std::atomic<bool> m_running{ false };
    std::atomic<bool> m_paused{ false };
};

} // namespace updraft::desk
