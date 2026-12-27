// +--------------------------------------------------------------------------------------------------+
// | File:        KindFiles.h                                                                         |
// | Description: The answer file names of each installer kind.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/BootProfile.h"

namespace updraft::agent
{

// The answer file names of each installer kind.
struct KindFiles
{
    fleet::BootProfile::Kind kind;
    const char* config;
    const char* extra;
};

} // namespace updraft::agent
