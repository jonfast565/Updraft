// +--------------------------------------------------------------------------------------------------+
// | File:        Backends.h                                                                          |
// | Description: Picks the way to show and steer the screen that fits this computer's session, or    |
// |              the one for unattended screens.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Desktop.h"

#include <memory>
#include <string>

namespace updraft::desk
{

class UPDRAFT_DESK_EXPORT Backends
{
public:
    // The backend for the session this process runs in, or an UnsupportedDesktop. Making it captures nothing and asks
    // for nothing.
    static std::unique_ptr<Desktop> make(const std::string& stateDir);
    // For the agent's own helper, which runs with the system's rights: whatever is on this machine's screen, the
    // sign-in screen, the lock screen and the system's prompts as well.
    static std::unique_ptr<Desktop> unattended();
};

} // namespace updraft::desk
