// +--------------------------------------------------------------------------------------------------+
// | File:        LocalInput.h                                                                        |
// | Description: The person's own mouse and keyboard while somebody else controls the desktop.       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"

namespace updraft::desk
{

// The person's own mouse and keyboard while somebody else controls the desktop. Cannot: this system does not let us, or
// could not.
enum class LocalInput
{
    Free,
    Held,
    Cannot
};

} // namespace updraft::desk
