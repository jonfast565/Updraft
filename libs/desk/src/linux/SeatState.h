// +--------------------------------------------------------------------------------------------------+
// | File:        SeatState.h                                                                         |
// | Description: Who is at the machine's own screen, for a program outside every session: from       |
// |              systemd-logind's first seat.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Frame.h"
#include "updraft/desk/SessionState.h"

#include <chrono>
#include <string>
#include <string_view>

namespace updraft::desk
{

// Who is at the machine's own screen, for a program outside every session: from systemd-logind's first seat. Without
// logind it is nobody.
class SeatState
{
public:
    SessionState state();
    // What `loginctl show-session` says of the session on the screen. A sign-in screen is a session too, of the class
    // "greeter".
    static SessionState judge(std::string_view properties);
    static std::string session(std::string_view seat); // from /run/systemd/seats/seat0; "" when none is there

private:
    Clock::time_point m_asked{};
    SessionState m_state = SessionState::NoUser;
};

} // namespace updraft::desk
