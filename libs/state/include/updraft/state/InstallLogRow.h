// +--------------------------------------------------------------------------------------------------+
// | File:        InstallLogRow.h                                                                     |
// | Description: One thing a version installed (file, dir, envvar, ...), for uninstalling it later.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/state/Export.h"

#include <string>

namespace updraft
{

// One thing a version installed (file, dir, envvar, ...), for uninstalling it later.
struct UPDRAFT_STATE_EXPORT InstallLogRow
{
    std::string kind;
    std::string target;
    std::string meta;
};

} // namespace updraft
