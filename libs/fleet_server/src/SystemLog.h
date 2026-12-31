// +--------------------------------------------------------------------------------------------------+
// | File:        SystemLog.h                                                                         |
// | Description: The platform's syslog (POSIX syslog(3); macOS shows it in the unified log).         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <string>

// The platform's syslog (POSIX syslog(3); macOS shows it in the unified log). Windows has none. Not named Syslog.h: on
// a case-insensitive disk that is <syslog.h>.
class SystemLog
{
public:
    static bool available();
    static void write(const std::string& line); // facility daemon, level notice, as updraftfleetd
};
