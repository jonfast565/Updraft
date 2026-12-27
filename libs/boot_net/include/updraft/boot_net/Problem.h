// +--------------------------------------------------------------------------------------------------+
// | File:        Problem.h                                                                           |
// | Description: Why something can't run: a code for the results and the reason in words.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/boot_net/Export.h"

#include <string>

namespace updraft::boot_net
{

// Why something can't run: a code for the results and the reason in words. No code: it runs.
struct UPDRAFT_BOOT_NET_EXPORT Problem
{
    std::string code;
    std::string detail;

    explicit operator bool() const { return !code.empty(); }
};

} // namespace updraft::boot_net
