// +--------------------------------------------------------------------------------------------------+
// | File:        VirtualBox.h                                                                        |
// | Description: VBoxManage: keeps the VMs it was told to make, by UUID.                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/VirtualBoxHost.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::vm_hosts;

// VBoxManage: keeps the VMs it was told to make, by UUID.
struct VirtualBox
{
    std::vector<std::vector<std::string>> calls;
    std::map<std::string, std::map<std::string, std::string>> vms; // UUID or name -> showvminfo
    std::string failing;
    std::pair<std::string, std::string> copied; // a disk that comes along with a clone
    int locked = 0;
    int pauses = 0;
    VirtualBoxHost host
    {
        "/v/VBoxManage",
        [this](const std::string&, const std::vector<std::string>& a)
        {
            return run(a);
        },
        {},
        [this](int)
        {
            ++pauses;
        }
    };

    static std::string after(const std::vector<std::string>& a, const std::string& option)
    {
        const auto it = std::ranges::find(a, option);

        return it == a.end() || it + 1 == a.end() ? std::string() : *(it + 1);
    }

    base::Process::Outcome run(const std::vector<std::string>& a);

    std::string line(const std::string& command) const;
};
