// +--------------------------------------------------------------------------------------------------+
// | File:        Seen.h                                                                              |
// | Description: X11: what the display server sees of the pointer's position and of keys held down.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Display.h"

#include <cstring>
#include <X11/Xlib.h>
#include <cstdio>
#include <sys/wait.h>

using namespace updraft::desk;

struct Seen
{
    ::Display* d = XOpenDisplay(nullptr);

    std::pair<int, int> pointer() const;

    bool anyKey() const;
};
