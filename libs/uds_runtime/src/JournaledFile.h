// +--------------------------------------------------------------------------------------------------+
// | File:        JournaledFile.h                                                                     |
// | Description: A generated file (desktop entry, plist, unit, JSON record) written with full        |
// |              journaling and logged for uninstall.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/OpEnv.h"
#include "updraft/uds/OpOutcome.h"

#include <string>

namespace updraft::uds
{

// A generated file (desktop entry, plist, unit, JSON record) written with full journaling and logged for uninstall.
class JournaledFile
{
public:
    static OpOutcome write(OpEnv& env, const std::string& op, const std::string& path, std::string_view data, int mode);
};

} // namespace updraft::uds
