// +--------------------------------------------------------------------------------------------------+
// | File:        OsType.h                                                                            |
// | Description: VirtualBox's names for one guest system on arm64 and amd64.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::agent
{

struct OsType
{
    const char* guest;
    const char* arm64;
    const char* amd64;
}; // VBoxManage list ostypes

} // namespace updraft::agent
