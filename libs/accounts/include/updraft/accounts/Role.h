// +--------------------------------------------------------------------------------------------------+
// | File:        Role.h                                                                              |
// | Description: What someone may do on the fleet server, each role including the one before.        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/accounts/Export.h"

namespace updraft::accounts
{

// What someone may do on the fleet server, each role including the one before. A role is never sent to an agent and
// means nothing to one: machines run signed commands only.
enum class Role
{
    Viewer,
    Operator,
    Admin
};

} // namespace updraft::accounts
