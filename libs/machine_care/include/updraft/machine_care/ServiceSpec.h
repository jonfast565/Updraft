// +--------------------------------------------------------------------------------------------------+
// | File:        ServiceSpec.h                                                                       |
// | Description: What the OS service definition starts.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/AppPaths.h"
#include "updraft/machine_care/Export.h"

#include <string>

namespace updraft::agent
{

using Scope = base::AppPaths::Scope;

// What the OS service definition starts.
struct ServiceSpec
{
    std::string exePath;    // absolute path of updraftd
    std::string configPath; // absolute path of the agent config
    Scope scope = Scope::System;
    std::string logPath; // optional
};

} // namespace updraft::agent
