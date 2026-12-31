#include "VmCommand.h"

#include "fleet/ExampleFiles.h"
#include "fleet/FleetVerb.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/ProfilesFile.h"
#include "updraft/fleet/Vms.h"
#include "VmExample.h"

#include <algorithm>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

using updraft::base::CommandLine;
using updraft::base::Json;

namespace
{

const VmExample kVmExamples[] =
{
    {
        "fusion",
        "arm64",
        "00:50:56:00:12:34",
        "vmware",
        "ipxe-disk"
    },
    {
        "utm",
        "arm64",
        "52:54:00:12:34:56",
        "qemu",
        "ipxe-disk"
    },
    {
        "libvirt",
        "amd64",
        "52:54:00:12:34:56",
        "qemu",
        "ipxe-disk"
    },
    {
        "hyperv",
        "amd64",
        "00:15:5d:00:12:34",
        "none",
        "disk"
    },
    {
        "tart",
        "arm64",
        "52:54:00:12:34:56",
        "none",
        "disk"
    },
    {
        "virtualbox",
        "amd64",
        "08:00:27:12:34:56",
        "none",
        "ipxe-disk"
    },
    {
        "proxmox",
        "amd64",
        "bc:24:11:12:34:56",
        "qemu",
        "disk"
    },
    {
        "qemu",
        "arm64",
        "52:54:00:12:34:56",
        "qemu",
        "ipxe-disk"
    },
};

}

// Tart VMs come from a template: there is nothing to install, so no netboot profiles.
int VmCommand::tartExample(Json vm, const std::string& dir)
{
    vm.set("template", "debian-base");

    Json list = Json::Array{};

    list.push(std::move(vm));

    if (const int rc = ExampleFiles::write(dir, { { "vms.json", Json().set("vms", std::move(list)).dump(2) + "\n" } });
        rc != FleetVerb::kOk)
    {
        return rc;
    }

    std::cout << "wrote " << dir
              << "/vms.json (lab01, a copy of the owner's template \"debian-base\", on the owner's network \"lab\")\n"
              << "next: updraftctl fleet push ... --action vm --vms " << dir << "/vms.json --machine VM_HOST_ID\n";
    return FleetVerb::kOk;
}

// The example's profiles for the VM's own MAC, or the VM would find nothing to install.
std::string VmCommand::profilesFor(const std::string& profiles, const std::string& mac)
{
    const auto doc = Json::parse(profiles);
    Json profile = (*doc)["profiles"].array().front();

    profile.set("mac", mac);
    return Json().set("profiles", Json::Array{ std::move(profile) }).dump(2) + "\n";
}

CommandLine VmCommand::options()
{
    CommandLine line("updraftctl fleet vm", "Virtual machines for the VM host role");

    line.add({ "dir", "folder", "where to write vms.json, profiles.json and the answer file", "" })
        .add({ "hypervisor", "name", updraft::fleet::Vms::hypervisorList(), "" })
        .add({ "guest", "name", "debian (default) or windows", "" })
        .add({ "arch", "name", "arm64 or amd64 (default: arm64 on a Mac's hypervisors, amd64 on the others)", "" })
        .positionals(1, 1, "example");
    return line;
}

Json VmCommand::vmSpec(const std::string& guest, const std::string& arch)
{
    const bool windows = guest == "windows";

    return Json()
        .set("arch", arch)
        .set("cpus", windows ? 4 : 2)
        .set("memory_mib", windows ? 4096 : 2048)
        .set("disk_gib", windows ? 64 : 20)
        .set("guest", guest);
}

void VmCommand::sayNext(const std::string& dir, const std::string& guest, const std::string& arch)
{
    std::cout
        << (guest == "windows"
                ? "next: copy WinPE's files out of the ISO (updraftctl fleet netboot windows-files), fetch them, the drivers, the\n"
                  "      tools .zip and ipxe-" +
                      arch + ".efi to the VM host, set the lab password, put their SHA-256s in, then\n"
                : "next: fetch the " + arch + " kernel and initrd and ipxe-" + arch +
                      ".efi to the VM host, put their SHA-256s in, then\n")
        << "      updraftctl fleet push ... --action netboot --profiles " << dir
        << "/profiles.json --machine VM_HOST_ID\n"
        << "      updraftctl fleet push ... --action vm --vms " << dir << "/vms.json --machine VM_HOST_ID\n";
}

Json VmCommand::labVm(const std::string& hypervisor, const std::string& mac, const std::string& boot)
{
    Json vm;

    vm.set("op", "create")
        .set("name", "lab01")
        .set("hypervisor", hypervisor)
        .set("mac", mac)
        .set("network", "lab")
        .set("boot", boot)
        .set("start", true);
    return vm;
}

int VmCommand::run(const std::vector<std::string>& args)
{
    using updraft::fleet::ProfilesFile;
    CommandLine line = options();
    std::string why;
    const std::string hypervisor =
        line.parse(args, &why) && !line.helpRequested() ? line.value("hypervisor") : std::string();
    const std::string guest = line.isSet("guest") ? line.value("guest") : "debian";

    const auto matches = [&](const VmExample& example)
    {
        return hypervisor == example.hypervisor;
    };

    const auto found = std::find_if(std::begin(kVmExamples), std::end(kVmExamples), matches);
    const std::string arch = line.isSet("arch")               ? line.value("arch")
                             : found == std::end(kVmExamples) ? ""
                                                              : found->arch;

    if (found == std::end(kVmExamples) || (guest != "debian" && guest != "windows") ||
        (arch != "arm64" && arch != "amd64") || line.positional().empty() || line.positional()[0] != "example" ||
        !line.isSet("dir"))
    {
        std::cerr
            << "usage: updraftctl fleet vm example --hypervisor fusion|utm|libvirt|hyperv|tart|virtualbox|proxmox|qemu --dir DIR [--guest debian|windows] [--arch arm64|amd64]\n";
        return FleetVerb::kUsage;
    }

    const ProfilesFile::Example example = ProfilesFile::example(guest, arch, found->guestTools);
    Json vm = labVm(hypervisor, found->mac, found->boot);

    if (hypervisor == "tart")
    {
        return tartExample(std::move(vm), line.value("dir"));
    }

    vm.set("spec", vmSpec(guest, arch));

    Json list = Json::Array{};

    list.push(std::move(vm));

    updraft::fleet::Vms checked;
    if (!updraft::fleet::Vms::read(list, &checked, &why))
    {
        std::cerr << "updraftctl fleet vm: " << why << "\n";
        return FleetVerb::kUsage;
    }

    const std::string dir = line.value("dir");

    if (const int rc = ExampleFiles::write(dir,
    {
        { "vms.json", Json().set("vms", std::move(list)).dump(2) + "\n" },
        { "profiles.json", profilesFor(example.profiles, found->mac) },
        { example.configName, example.config }
    });
        rc != FleetVerb::kOk)
    {
        return rc;
    }

    std::cout << "wrote " << dir << "/vms.json, profiles.json and " << example.configName << " (lab01, " << found->mac
              << ", on the owner's network \"lab\")\n";
    sayNext(dir, guest, arch);
    return FleetVerb::kOk;
}
