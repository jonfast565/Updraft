// +--------------------------------------------------------------------------------------------------+
// | File:        MacProcess.h                                                                        |
// | Description: On a Mac, reads a process and its arguments from the kernel, leaving out the        |
// |              environment.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Process.h"
#include "updraft/manage/Process.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <csignal>
#include <pwd.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <sys/syscall.h>
#endif
#ifdef __APPLE__
#include <libproc.h>
#include <mach/mach_time.h>
#include <sys/sysctl.h>
#endif

namespace updraft::manage
{

#if !(defined(__linux__)) && (defined(__APPLE__))
class MacProcess
{
public:
    static Process from(const kinfo_proc& k);

    // How many arguments, the program's path, zeros, then the arguments; what comes after them is the environment,
    // which stays out.
    static std::string arguments(int pid);
};

#endif

} // namespace updraft::manage
