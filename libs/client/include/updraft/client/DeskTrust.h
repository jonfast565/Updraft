// +--------------------------------------------------------------------------------------------------+
// | File:        DeskTrust.h                                                                         |
// | Description: Why a request may be believed.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/client/Export.h"

namespace updraft::client
{

// Why a request may be believed.
enum class DeskTrust
{
    System,     // the operating system says the agent runs as the system
    OwnAccount, // the agent runs as this user: any program of theirs could have sent this, so they are always asked
};

} // namespace updraft::client
