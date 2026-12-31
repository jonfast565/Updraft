// +--------------------------------------------------------------------------------------------------+
// | File:        VendorWork.h                                                                        |
// | Description: The same for the thread that runs a vendor's installer.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/ExternalInstaller.h"
#include "updraft/base/Json.h"
#include "updraft/model/InstallerSpec.h"

#include <atomic>
#include <cstdint>
#include <string>

namespace updraft::agent
{

// The same for the thread that runs a vendor's installer.
struct VendorWork
{
    InstallerSpec spec;
    std::string file;
    std::string sha;
    std::int64_t size = 0;
    std::string os;
    std::atomic<bool>* cancel = nullptr;
    base::Json old; // what to remove before going back
    ExternalInstaller::Applications apps;
};

} // namespace updraft::agent
