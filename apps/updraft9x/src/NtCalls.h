// +--------------------------------------------------------------------------------------------------+
// | File:        NtCalls.h                                                                           |
// | Description: Windows: looks up calls by name in system libraries, for those that the oldest      |
// |              versions lack.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "SystemDll.h"

#include <accctrl.h>
#include <cstdio>

namespace updraft::win9x
{

class NtCalls
{
public:
    template <typename F>
    static F* find(const char* dll, const char* name)
    {
        return SystemDll::find<F>(dll, name);
    }

    static constexpr const char* kKernel = "kernel32.dll";
};

} // namespace updraft::win9x
