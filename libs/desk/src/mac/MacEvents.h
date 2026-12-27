// +--------------------------------------------------------------------------------------------------+
// | File:        MacEvents.h                                                                         |
// | Description: What LocalHold says of an event of the window server's.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/LocalHold.h"

#include <ApplicationServices/ApplicationServices.h>

namespace updraft::desk
{

// What LocalHold says of an event of the window server's.
struct MacEvents
{
    static LocalHold::Answer ask(LocalHold& state, CGEventType type, CGEventRef event);

private:
    static LocalHold::Answer modifier(LocalHold& state, std::uint32_t code, CGEventFlags flags);
};

} // namespace updraft::desk
