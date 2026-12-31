// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxSession.h                                                                      |
// | Description: Whether this user's session is on screen and unlocked, from systemd-logind          |
// |              (loginctl).                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"
#include "updraft/desk/Frame.h"
#include "updraft/desk/SessionState.h"

#include <condition_variable>
#include <mutex>
#include <string>
#include <string_view>

namespace updraft::desk
{

// Whether this user's session is on screen and unlocked, from systemd-logind (loginctl). Without it the answer is
// Unknown, and nothing is shared. While somebody keeps asking, a thread keeps the answer at most about 300 ms old.
class LinuxSession
{
public:
    SessionState state();
    static SessionState parse(std::string_view properties); // "Active=yes\nLockedHint=no\n..."
    // logind only knows of a lock if the locker tells it, and i3lock, slock or xscreensaver do not. So "unlocked"
    // counts only on desktops whose own locker does (`desktop`: XDG_CURRENT_DESKTOP); elsewhere it is not known.
    static SessionState judge(SessionState logind, std::string_view desktop);
    ~LinuxSession();

private:
    static SessionState ask();
    void watch();
    std::mutex m_lock;
    std::condition_variable m_wake;
    base::ThreadHandle m_thread;
    bool m_watching = false;
    bool m_over = false;
    Clock::time_point m_asked{}; // by state()
    SessionState m_state = SessionState::Unknown;
};

} // namespace updraft::desk
