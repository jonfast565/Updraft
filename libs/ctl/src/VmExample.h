// +--------------------------------------------------------------------------------------------------+
// | File:        VmExample.h                                                                         |
// | Description: What the VM example differs in between hypervisors.                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstdio>
#include <cstdlib>

// What the VM example differs in between hypervisors. Hyper-V VMs start from the network by themselves.
struct VmExample
{
    const char* hypervisor;
    const char* arch;
    const char* mac;
    const char* guestTools;
    const char* boot;
};
