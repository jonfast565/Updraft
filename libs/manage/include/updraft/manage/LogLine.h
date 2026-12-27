// +--------------------------------------------------------------------------------------------------+
// | File:        LogLine.h                                                                           |
// | Description: One line of a machine's log, with its time, level and source.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/Export.h"
#include "updraft/manage/LogLevel.h"

#include <cstdint>
#include <string>

namespace updraft::manage
{

struct LogLine
{
    std::int64_t ms = 0; // since 1970
    LogLevel level = LogLevel::Info;
    std::string source;
    std::string text;
};

} // namespace updraft::manage
