// +--------------------------------------------------------------------------------------------------+
// | File:        VmCommand.h                                                                         |
// | Description: updraftctl fleet vm example --dir DIR --hypervisor NAME: a VM list and the netboot  |
// |              profiles that install it (Debian or Windows, the hypervisor's guest tools), with    |
// |              the same MAC in both.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"

#include <string>
#include <vector>

// updraftctl fleet vm example --dir DIR --hypervisor NAME: a VM list and the netboot profiles that install it (Debian
// or Windows, the hypervisor's guest tools), with the same MAC in both.
class VmCommand
{
public:
    static int run(const std::vector<std::string>& args);

private:
    static int tartExample(updraft::base::Json vm, const std::string& dir);
    static std::string profilesFor(const std::string& profiles, const std::string& mac);
    static updraft::base::CommandLine options();
    // The VM of the example, without its spec.
    static updraft::base::Json labVm(const std::string& hypervisor, const std::string& mac, const std::string& boot);
    static updraft::base::Json vmSpec(const std::string& guest, const std::string& arch);
    static void sayNext(const std::string& dir, const std::string& guest, const std::string& arch);
};
