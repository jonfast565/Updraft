// +--------------------------------------------------------------------------------------------------+
// | File:        PacRun.h                                                                            |
// | Description: On a Mac, what one run of a proxy auto-config script answered.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CfRelease.h"

#ifdef __APPLE__
#include <CFNetwork/CFNetwork.h>
#include <CoreFoundation/CoreFoundation.h>
#include <algorithm>
#include <cstring>
#include <memory>
#include <type_traits>
#endif
#if !(defined(__APPLE__)) && (defined(_WIN32))
#include <windows.h>
#include <winhttp.h>
#endif

namespace updraft::io
{

#ifdef __APPLE__
struct PacRun
{
    template <typename T>
    using Cf = std::unique_ptr<std::remove_pointer_t<T>, CfRelease>;

    bool done = false;
    Cf<CFArrayRef> proxies;
};

#endif

} // namespace updraft::io
