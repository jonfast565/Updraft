// +--------------------------------------------------------------------------------------------------+
// | File:        Queue.h                                                                             |
// | Description: PostEvent that gives back the event in the system's queue, to say where and with    |
// |              which keys it was.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <Events.h>
#include <LowMem.h>
#include <OSUtils.h>
#include <Resources.h>
#include <TextUtils.h>
#include <Timer.h>

namespace updraft::macos9
{

// PostEvent that gives back the event in the system's queue, to say where and with which keys it was. 68K programs have
// no function for it, only the trap.
class Queue
{
public:
    static EvQElPtr add(short what, long message);
};

} // namespace updraft::macos9
