#include "NetbootCommand.h"

#include "fleet/ExampleFiles.h"
#include "fleet/FleetVerb.h"
#include "updraft/base/CommandLine.h"
#include "updraft/fleet/ProfilesFile.h"
#include "WindowsFiles.h"

#include <iostream>
#include <string>
#include <vector>

int NetbootCommand::run(const std::vector<std::string>& args)
{
    using updraft::fleet::ProfilesFile;

    if (!args.empty() && args[0] == "windows-files")
    {
        return WindowsFiles::run(std::vector<std::string>(args.begin() + 1, args.end()));
    }

    updraft::base::CommandLine line("updraftctl fleet netboot", "Boot profiles for the boot server role");

    line.add({ "kind", "kind", "debian, ubuntu, rhel, windows or proxmox", "" })
        .add({ "dir", "folder", "where to write profiles.json and the answer file", "" })
        .add({ "arch", "arch", "amd64 (default) or arm64", "" })
        .add({ "hypervisor", "name", "vmware or qemu: the guest tools to install (default none)", "" })
        .positionals(1, 1, "example");

    std::string why;
    const bool parsed = line.parse(args, &why) && !line.helpRequested();
    const ProfilesFile::Example example =
        ProfilesFile::example(line.value("kind"), line.isSet("arch") ? line.value("arch") : "amd64",
                              line.isSet("hypervisor") ? line.value("hypervisor") : "none");

    if (!parsed || line.positional()[0] != "example" || example.profiles.empty() || !line.isSet("dir"))
    {
        std::cerr
            << "usage: updraftctl fleet netboot example --kind debian|ubuntu|rhel|windows|proxmox --dir DIR [--arch amd64|arm64] [--hypervisor vmware|qemu]\n"
               "       updraftctl fleet netboot windows-files ISO-OR-FOLDER --dir DIR [--name PREFIX]\n";
        return FleetVerb::kUsage;
    }

    const std::string dir = line.value("dir");

    if (const int rc =
            ExampleFiles::write(dir, { { "profiles.json", example.profiles }, { example.configName, example.config } });
        rc != FleetVerb::kOk)
    {
        return rc;
    }

    std::cout << "wrote " << dir << "/profiles.json and " << dir << "/" << example.configName << "\n";

    if (line.value("kind") == "windows")
    {
        std::cout
            << "next: set the MAC, host name and the lab password (REPLACE-ME); copy WinPE's files out of the ISO\n"
            << "      (updraftctl fleet netboot windows-files ISO --dir D), fetch them, the drivers and the tools .zip to the\n"
            << "      boot server, put their SHA-256s in; the boot server needs netboot.windows (wimboot, the share); then\n"
            << "      updraftctl fleet push ... --action netboot --profiles " << dir
            << "/profiles.json --machine BOOT_SERVER_ID\n";
        return FleetVerb::kOk;
    }

    std::cout << "next: set the MAC and host name, fetch the kernel and initrd"
              << (line.value("kind") == "ubuntu" ? " and the ISO" : "")
              << " to the boot server (push --action fetch), put their SHA-256s in, then\n"
              << "      updraftctl fleet push ... --action netboot --profiles " << dir
              << "/profiles.json --machine BOOT_SERVER_ID\n";
    return FleetVerb::kOk;
}
