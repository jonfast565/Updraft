// +--------------------------------------------------------------------------------------------------+
// | File:        Sys.h                                                                               |
// | Description: This process (QCoreApplication::applicationPid).                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Arch.h"
#include "updraft/base/Platform.h"

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace updraft::test
{

// This process (QCoreApplication::applicationPid).
class Sys
{
public:
    static std::int64_t pid()
    {
#ifdef _WIN32
        return std::int64_t(_getpid());
#else
        return std::int64_t(::getpid());
#endif
    }

    // QSysInfo::currentCpuArchitecture's names for the CPU this runs on: "arm64", "x86_64", "i386".
    static std::string cpuArchitecture()
    {
        switch (base::Platform::currentArch())
        {
        case base::Arch::Arm64:
            return "arm64";
        case base::Arch::X64:
            return "x86_64";
        case base::Arch::X86:
            return "i386";
        default:
            return "unknown";
        }
    }
};

} // namespace updraft::test
