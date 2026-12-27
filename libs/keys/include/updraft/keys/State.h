// +--------------------------------------------------------------------------------------------------+
// | File:        State.h                                                                             |
// | Description: Whether a stored key is in use, retired so that it only opens old things, or        |
// |              waiting to take over.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/keys/Export.h"

namespace updraft::keys
{

enum class State
{
    Active,
    Retired,
    Next
}; // retired: approves nothing any more, but still opens what was sealed to it; next: approves nothing yet

} // namespace updraft::keys
