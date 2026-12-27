// +--------------------------------------------------------------------------------------------------+
// | File:        Os.h                                                                                |
// | Description: The operating systems that are told apart.                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

namespace updraft::base
{

enum class Os
{
    Windows,
    MacOS,
    Linux,
    Haiku,
    Unknown
};

} // namespace updraft::base
