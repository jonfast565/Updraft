// +--------------------------------------------------------------------------------------------------+
// | File:        DesktopConfig.h                                                                     |
// | Description: Screen sharing, mouse and keyboard control, and macros, from signed desktop and     |
// |              macro commands.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/Export.h"

#include <string>

namespace updraft::agent
{

// Screen sharing, mouse and keyboard control, and macros, from signed desktop and macro commands. All off until the
// owner turns them on, and nothing in a command can change these.
struct UPDRAFT_AGENT_CONFIG_EXPORT DesktopConfig
{
    bool enabled = false; // seeing the screen
    bool control = false; // also moving the mouse and typing
    bool macros = false;  // playing macros
    bool ask = true;      // the person at the machine must allow each session and macro
    int maxMinutes = 60;  // the longest one session may last
    int maxFps = 60;
    bool unattended =
        // a machine-wide agent: also at the sign-in screen, a locked screen and the system's own prompts, and
        // nobody is asked
        false;
    bool holdInput =
        // while somebody controls it, the machine's own mouse and keyboard do nothing, where the system lets us
        true;
    bool sound = false;      // hearing what the machine plays, and speaking through its loudspeaker
    bool microphone = false; // listening to its microphone: the person there is asked each time, whatever `ask` says

    std::string problem() const; // with what was read; "" = none
};

} // namespace updraft::agent
