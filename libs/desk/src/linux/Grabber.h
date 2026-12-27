// +--------------------------------------------------------------------------------------------------+
// | File:        Grabber.h                                                                           |
// | Description: Pictures of one monitor, on its own thread and connection.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../PointerTeller.h"
#include "ShmImage.h"
#include "X.h"
#include "X11DesktopMonitor.h"
#include "updraft/desk/PointerShape.h"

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
#include <optional>

namespace updraft::desk
{

// Pictures of one monitor, on its own thread and connection.
class Grabber
{
public:
    // With `apart` the pointer goes there, and is not drawn in.
    Grabber(const X11DesktopMonitor& m, int fps, Desktop::FrameSink sink, Desktop::PointerSink apart)
        : m_monitor(m),
          m_fps(fps),
          m_sink(std::move(sink)),
          m_apart(std::move(apart))
    {}

    bool ready();

    // False when the X server went away.
    bool run(const std::atomic<bool>& on);

private:
    // Takes the picture as it is now and gives it on; false: there is none.
    bool show(Frame frame);

    // Without XDamage anything may have changed, and the codec finds out what did.
    bool changed(std::vector<Rect>* dirty);

    void tellPointer();

    bool movePointer(std::vector<Rect>* dirty);

    void readPointer();

    X m_x;
    X11DesktopMonitor m_monitor;
    int m_fps;
    Desktop::FrameSink m_sink;
    std::optional<ShmImage> m_image;
    PointerShape m_pointer;
    PointerTeller m_apart;
    int m_pointerX = 0;
    int m_pointerY = 0;
    int m_hotX = 0;
    int m_hotY = 0;
    unsigned long m_pointerSerial = 0;
#ifdef UPDRAFT_DESK_XDAMAGE
    Damage m_damage = 0;
    int m_damageEvent = 0;
#endif
};

} // namespace updraft::desk
