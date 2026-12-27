// +--------------------------------------------------------------------------------------------------+
// | File:        Limits.h                                                                            |
// | Description: The most of everything one side sends, so that nothing a system says ends the       |
// |              session.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/Export.h"
#include "updraft/manage/LogLine.h"
#include "updraft/manage/Process.h"
#include "updraft/manage/Service.h"

#include <string>
#include <string_view>

namespace updraft::manage
{

// The most of everything one side sends, so that nothing a system says ends the session.
class UPDRAFT_MANAGE_EXPORT Limits
{
public:
    static constexpr std::size_t kName = 256;
    static constexpr std::size_t kTitle = 400;
    static constexpr std::size_t kCommand = 1000;
    static constexpr std::size_t kText = 4000;
    static constexpr std::size_t kCode = 40;
    static constexpr std::size_t kServices = 4000;
    static constexpr std::size_t kProcesses = 10000;
    static constexpr std::size_t kSources = 4000;
    static std::string cut(std::string_view s, std::size_t most); // valid UTF-8, one line
    static bool serviceName(const std::string& name); // one a setting may hold: a line, and no option of a tool
    static Service tidy(Service s);
    static Process tidy(Process p);
    static LogLine tidy(LogLine l);
};

} // namespace updraft::manage
