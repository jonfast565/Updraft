// +--------------------------------------------------------------------------------------------------+
// | File:        MacProcess.h                                                                        |
// | Description: On a Mac, reads a process and its arguments from the kernel, leaving out the        |
// |              environment.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Process.h"
#include "updraft/manage/Process.h"

#include <cerrno>
#include <csignal>
#include <pwd.h>
#include <unistd.h>
#include <libproc.h>
#include <mach/mach_time.h>
#include <sys/sysctl.h>

namespace updraft::manage
{

class MacProcess
{
public:
    static Process from(const kinfo_proc& k);

    // How many arguments, the program's path, zeros, then the arguments; what comes after them is the environment,
    // which stays out.
    static std::string arguments(int pid);
};

} // namespace updraft::manage
