// +--------------------------------------------------------------------------------------------------+
// | File:        Libvirt.h                                                                           |
// | Description: virsh and qemu-img: keeps what was defined and answers from it.                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/vm_hosts/LibvirtHost.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::vm_hosts;

// virsh and qemu-img: keeps what was defined and answers from it.
struct Libvirt
{
    static base::Process::Outcome answer(std::string out, int code = 0, std::string err = {});

    std::vector<std::string> calls;
    std::string defined;
    std::string state = "shut off";
    std::string saved = "no";
    std::string failing;
    std::string others = "other\n";
    std::map<std::string, std::string> templates;
    bool kvm = true;
    bool uefi = false;
    bool old = false;
    std::string snapshots;
    std::string info = R"({"actual-size":1000})";
    std::string image = "\x89PNG\r\n\x1a\nrest";
    LibvirtHost host
    {
        "/usr/bin/virsh",
        "/usr/bin/qemu-img",
        [this](const std::string& program, const std::vector<std::string>& a)
        {
            return run(program, a);
        }
    };

    base::Process::Outcome run(const std::string& program, std::vector<std::string> a);

    bool called(const std::string& start) const
    {
        const auto matches = [&](const std::string& c)
        {
            return c.starts_with(start);
        };

        return std::ranges::any_of(calls, matches);
    }
};
