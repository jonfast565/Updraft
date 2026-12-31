// +--------------------------------------------------------------------------------------------------+
// | File:        GuestType.h                                                                         |
// | Description: Fusion's guest types for vmcli -c, by guest and architecture.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::vm_hosts
{

// Fusion's guest types for vmcli -c, by guest and architecture.
struct GuestType
{
    const char* guest;
    const char* arm64;
    const char* amd64;
};

} // namespace updraft::vm_hosts
