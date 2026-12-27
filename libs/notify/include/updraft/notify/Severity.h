// +--------------------------------------------------------------------------------------------------+
// | File:        Severity.h                                                                          |
// | Description: How urgent a notification is.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/notify/Export.h"

namespace updraft::notify
{

enum class Severity
{
    Info,
    Warning,
    Critical
};

} // namespace updraft::notify
