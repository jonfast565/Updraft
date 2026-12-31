// +--------------------------------------------------------------------------------------------------+
// | File:        ConsoleLinks.h                                                                      |
// | Description: What ConsoleCore lends to its desks, which don't know it.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/console_core/PushAgain.h"
#include "updraft/console_core/ScriptDesk.h"

namespace updraft::fleet_ui
{

class ConsoleCore;

// What ConsoleCore lends to its desks, which don't know it.
class ConsoleLinks
{
public:
    static ScriptDesk::Console ofScripts(ConsoleCore* core);
    static PushAgain::Console ofPushes(ConsoleCore* core);
};

} // namespace updraft::fleet_ui
