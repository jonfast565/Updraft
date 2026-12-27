// +--------------------------------------------------------------------------------------------------+
// | File:        Role.h                                                                              |
// | Description: The rights docs/vms.md lists: VMs in the pool, disks on the storage, cards on the   |
// |              bridge, nothing else.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::agent
{

// The rights docs/vms.md lists: VMs in the pool, disks on the storage, cards on the bridge, nothing else.
struct Role
{
    const char* name;
    const char* rights;
};

} // namespace updraft::agent
