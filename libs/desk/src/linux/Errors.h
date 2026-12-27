// +--------------------------------------------------------------------------------------------------+
// | File:        Errors.h                                                                            |
// | Description: Xlib ends the program on any error unless told otherwise.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Display.h"

#include <X11/XKBlib.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/extensions/XTest.h>
#include <X11/extensions/Xfixes.h>
#include <X11/keysym.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
#include <set>

namespace updraft::desk
{

// Xlib ends the program on any error unless told otherwise. Errors on our own connections (a monitor that changed its
// size under a grab, a server without shared memory) are only counted; everyone else's go where they went before.
class Errors
{
public:
    static void watch(::Display* d) { change(d, true); }

    static void forget(::Display* d) { change(d, false); }

    static int count() { return s_count; }

private:
    static void change(::Display* d, bool add);

    static int handle(::Display* d, XErrorEvent* e);

    static inline std::mutex s_lock;
    static inline std::set<::Display*> s_ours;
    static inline std::atomic<int> s_count{ 0 };
    static inline XErrorHandler s_before = nullptr;
};

} // namespace updraft::desk
