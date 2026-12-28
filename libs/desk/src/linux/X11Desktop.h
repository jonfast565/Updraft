// +--------------------------------------------------------------------------------------------------+
// | File:        X11Desktop.h                                                                        |
// | Description: Linux: captures and steers the screen of an X11 session.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "LinuxSession.h"
#include "X.h"
#include "X11DesktopLocalEvents.h"
#include "updraft/desk/Desktop.h"
#include "updraft/desk/HeldInput.h"
#include "updraft/desk/WheelNotches.h"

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
#include <mutex>
#include <optional>
#include <thread>

namespace updraft::desk
{

class X11Desktop final : public Desktop
{
public:
#ifdef UPDRAFT_DESK_XI
    X11Desktop()
        : m_tells(X11DesktopLocalEvents().start())
    {} // whether this server lets us tell the person's input from ours
#endif
    ~X11Desktop() override { close(); }

    // Whether the server has what this needs. It opens a connection and closes it again.
    static bool usable(std::string* why);

    std::string backend() const override { return "x11"; }

    Permissions permissions() override
    {
        Permissions currentPermissions;
#ifdef UPDRAFT_DESK_XI
        currentPermissions.localInput = m_tells;
#endif

        return currentPermissions;
    }

    SessionState sessionState() override { return m_session.state(); }

    bool open(Scope scope, std::string* err) override;

    void close() override;

    std::vector<desk::Display> displays() override;

    bool startCapture(int display, int maxFps, FrameSink sink, std::string* err) override;

    bool pointerApart(PointerSink sink) override
    {
        m_pointerSink = std::move(sink);
        return m_pointerSink != nullptr;
    }

    void stopCapture() override
    {
        m_capturing = false;

        if (m_thread.joinable())
        {
            m_thread.join();
        }
    }

    bool inject(const InputEvent& e, std::string* err) override;

    void releaseAll() override;
#ifdef UPDRAFT_DESK_XI
    desk::LocalInput holdLocal(bool on) override { return m_local.hold(on); }

    Clock::time_point lastLocalInput() override { return m_local.last(); }
#endif
    void onEnded(EndedFn f) override
    {
        const std::lock_guard lock(m_endedLock);

        m_ended = std::move(f);
    }

private:
    void ended(const std::string& reason);

    bool post(const InputEvent& e, std::string* err);

    void wheel(unsigned back, unsigned on, int notches);

    // Finds the key and the shift state that make each character in the current layout. A character the layout does
    // not have is an error before anything of the text is typed.
    struct Stroke
    {
        unsigned key = 0;
        bool shift = false;
        bool altGr = false;
    };

    std::optional<Stroke> strokeFor(char32_t c);

    // Older layouts name some characters by their own keysym instead of the Unicode one; the euro is the common case.
    static bool XConvertsTo(KeySym s, char32_t c) { return c == 0x20AC && s == XK_EuroSign; }

    bool type(const std::string& utf8, std::string* err);

    std::mutex m_lock;
    std::mutex m_endedLock;
    std::unique_ptr<X> m_x; // input and the monitor list
    HeldInput m_held;
    WheelNotches m_wheelX;
    WheelNotches m_wheelY;
    LinuxSession m_session;
    EndedFn m_ended;
    PointerSink m_pointerSink; // the session's thread
    std::thread m_thread;
    std::atomic<bool> m_capturing{ false };
#ifdef UPDRAFT_DESK_XI
    X11DesktopLocalEvents m_local
    {
        [this]
        {
            ended("ended-here");
        }
    };
    const bool m_tells;
#endif
};

} // namespace updraft::desk
