// +--------------------------------------------------------------------------------------------------+
// | File:        PacRun.h                                                                            |
// | Description: On a Mac, what one run of a proxy auto-config script answered.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "CfRelease.h"

#include <CFNetwork/CFNetwork.h>
#include <CoreFoundation/CoreFoundation.h>
#include <algorithm>
#include <cstring>
#include <memory>
#include <type_traits>

namespace updraft::io
{

struct PacRun
{
    template <typename T>
    using Cf = std::unique_ptr<std::remove_pointer_t<T>, CfRelease>;

    bool done = false;
    Cf<CFArrayRef> proxies;
};

} // namespace updraft::io
