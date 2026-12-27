// +--------------------------------------------------------------------------------------------------+
// | File:        LogFilter.h                                                                         |
// | Description: Which lines of a machine's log to read: how far back, how severe, from where, with  |
// |              what text, and whether to follow.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/Export.h"
#include "updraft/manage/LogLevel.h"
#include "updraft/manage/LogLine.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace updraft::manage
{

struct UPDRAFT_MANAGE_EXPORT LogFilter
{
    static constexpr std::uint32_t kMaxMinutes = 30 * 24 * 60;
    static constexpr std::uint32_t kMost = 2000;
    std::uint32_t minutes = 60;       // how far back
    LogLevel level = LogLevel::Error; // this and worse
    // "" = any; the text wherever it is in the line, however its letters are written
    std::string source;
    std::string text;
    std::uint32_t most = 200; // only the newest that match
    bool follow = false;      // and then what comes, as it comes

    bool valid() const;
    // `also`: another name of the source, such as its service.
    bool matches(const LogLine& l, std::string_view also = {}) const;
};

} // namespace updraft::manage
