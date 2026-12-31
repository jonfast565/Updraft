// +--------------------------------------------------------------------------------------------------+
// | File:        OsType.h                                                                            |
// | Description: VirtualBox's names for one guest system on arm64 and amd64.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::vm_hosts
{

struct OsType
{
    const char* guest;
    const char* arm64;
    const char* amd64;
}; // VBoxManage list ostypes

} // namespace updraft::vm_hosts
