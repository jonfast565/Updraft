// +--------------------------------------------------------------------------------------------------+
// | File:        ServiceLog.h                                                                        |
// | Description: The file a service manager writes this program's output to (launchd's               |
// |              StandardErrorPath).                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <cstddef>
#include <string>

namespace updraft::base
{

// The file a service manager writes this program's output to (launchd's StandardErrorPath). Nothing else keeps it from
// growing for ever: systemd's journal has limits of its own, and Haiku keeps none. Windows throws a service's output
// away, so there the service names a file itself.
class UPDRAFT_BASE_EXPORT ServiceLog
{
public:
    static constexpr std::size_t kMost = 1024 * 1024;
    static constexpr std::size_t kKept = 256 * 1024;
    // For a program its service manager started: once the file is past kMost, only its newest kKept bytes stay.
    static void keepSmall();
    // On Windows: what goes to the standard error output is added to that file from here on, and once it is past kMost
    // it becomes "<file>.old". The folder must be one only administrators can write to. Elsewhere it does nothing.
    static void keepIn(const std::string& file);
    // The same for one open file, from the start of a line on. False when it was left alone.
    static bool keepSmall(int fd, std::size_t most, std::size_t kept);
};

} // namespace updraft::base
