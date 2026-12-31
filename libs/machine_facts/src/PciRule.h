// +--------------------------------------------------------------------------------------------------+
// | File:        PciRule.h                                                                           |
// | Description: A device maker that only virtual machines have, and the hypervisor it gives away.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once

namespace updraft::agent
{

struct PciRule
{
    const char* vendor;
    const char* hypervisor;
}; // makers of virtual devices only

} // namespace updraft::agent
