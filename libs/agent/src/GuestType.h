// +--------------------------------------------------------------------------------------------------+
// | File:        GuestType.h                                                                         |
// | Description: Fusion's guest types for vmcli -c, by guest and architecture.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::agent
{

// Fusion's guest types for vmcli -c, by guest and architecture.
struct GuestType
{
    const char* guest;
    const char* arm64;
    const char* amd64;
};

} // namespace updraft::agent
