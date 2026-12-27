// +--------------------------------------------------------------------------------------------------+
// | File:        SessionState.h                                                                      |
// | Description: Who is at the screen.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"

namespace updraft::desk
{

// Who is at the screen. Only Active is ever captured or controlled.
enum class SessionState
{
    Active,
    Secure,
    Locked,
    NoUser,
    Unknown
}; // Secure: Windows' UAC prompt

} // namespace updraft::desk
