// +--------------------------------------------------------------------------------------------------+
// | File:        LogLevel.h                                                                          |
// | Description: How severe a log line is, from error to debug.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/Export.h"

#include <cstdint>

namespace updraft::manage
{

enum class LogLevel : std::uint8_t
{
    Error,
    Warning,
    Info,
    Debug
};

} // namespace updraft::manage
