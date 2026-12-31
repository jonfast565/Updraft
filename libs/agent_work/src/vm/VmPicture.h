// +--------------------------------------------------------------------------------------------------+
// | File:        VmPicture.h                                                                         |
// | Description: What a VM's screen shows, read from the file a hypervisor's tool writes.            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/VmHost.h"

#include <string>

namespace updraft::agent
{

// What a VM's screen shows, read from the file a hypervisor's tool writes.
class VmPicture
{
public:
    static std::string take(vm_hosts::VmHost& host, const std::string& id, std::string* image); // "" or why not
};

} // namespace updraft::agent
