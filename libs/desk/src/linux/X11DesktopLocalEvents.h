// +--------------------------------------------------------------------------------------------------+
// | File:        X11DesktopLocalEvents.h                                                             |
// | Description: The person's own input: raw events, listened for on every device but XTest's own    |
// |              (Xlib does not say reliably which device a raw event came from, so ours are never   |
// |              asked for).                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "X.h"
#include "updraft/desk/LocalHold.h"
#include "updraft/desk/LocalInput.h"

#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/XTest.h>
#include <X11/extensions/Xfixes.h>
#include <X11/keysym.h>
#ifdef UPDRAFT_DESK_XDAMAGE
#include <X11/extensions/Xdamage.h>
#endif
#ifdef UPDRAFT_DESK_XRANDR
#include <X11/extensions/Xrandr.h>
#endif
#ifdef UPDRAFT_DESK_XI
#include <X11/extensions/XInput.h>
#include <X11/extensions/XInput2.h>
#endif
#include <sys/ipc.h>
#include <sys/shm.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include <functional>
#include <map>
#include <set>
#include <thread>

namespace updraft::desk
{

#ifdef UPDRAFT_DESK_XI
// The person's own input: raw events, listened for on every device but XTest's own (Xlib does not say reliably which
// device a raw event came from, so ours are never asked for). Only that something happened is noted, never what.
// Held, those devices are grabbed: the X server takes a grabbed one off the pointer and keyboard everybody shares, and
// gives it back when this connection is gone.
class X11DesktopLocalEvents
{
public:
    explicit X11DesktopLocalEvents(std::function<void()> out = {})
        : m_out(std::move(out))
    {}

    ~X11DesktopLocalEvents() { stop(); }

    desk::LocalInput hold(bool on);

    bool start();

    void stop()
    {
        m_on = false;

        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    Clock::time_point last() const { return m_last; }

private:
    void run(int opcode);

    void readEvents(int opcode); // those that wait

    // Everything a hand can move or press; whether it is a keyboard.
    std::map<int, bool> real() const;

    static bool keys(const XIDeviceInfo& d);

    bool anyDown(int id) const;

    static bool
    isPressed(const XInputClass& state); // one of the keys or buttons that this part of a device's state has

    void keepHold();

    bool grab(int id);

    void letGo();

    void heldEvent(XGenericEventCookie& c);

    X m_x;
    const std::function<void()> m_out;
    LocalHold m_hold;
    std::set<int> m_grabbed; // the thread's, as the next
    Clock::time_point m_looked{};
    std::atomic<desk::LocalInput> m_now{ desk::LocalInput::Free };
    std::atomic<bool> m_on{ false };
    std::atomic<Clock::time_point> m_last
    {
        Clock::time_point{}
    };
    std::thread m_thread;
};

#endif

} // namespace updraft::desk
