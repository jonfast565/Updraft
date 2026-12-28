#include "updraft/fleet/ProfilesFile.h"

#include "ExampleKind.h"
#include "ExampleNames.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/BootProfile.h"
#include "updraft/fleet/Fetch.h"
#include "updraft/fleet/GuestTools.h"
#include "updraft/fleet/Netboot.h"

#include <algorithm>
#include <map>
#include <set>

namespace updraft::fleet
{

using base::Json;

namespace
{

const char* kDebianConfig = R"(# Debian preseed: https://www.debian.org/releases/stable/example-preseed.txt
d-i debian-installer/locale string en_US.UTF-8
d-i keyboard-configuration/xkb-keymap select us
d-i netcfg/choose_interface select auto
d-i netcfg/get_hostname string {{hostname}}
d-i netcfg/get_domain string lab
d-i mirror/country string manual
d-i mirror/http/hostname string deb.debian.org
d-i mirror/http/directory string /debian
d-i mirror/http/proxy string
d-i passwd/root-login boolean false
d-i passwd/user-fullname string Lab
d-i passwd/username string lab
# replace with: mkpasswd -m sha-512
d-i passwd/user-password-crypted password !
d-i clock-setup/utc boolean true
d-i time/zone string UTC
# the largest disk, not a small boot disk next to it (a VM's iPXE disk) or install media
d-i partman/early_command string m=0; for d in $(list-devices disk); do s=$(cat /sys/block/${d#/dev/}/size); if [ "$s" -gt "$m" ]; then m=$s; t=$d; fi; done; debconf-set partman-auto/disk "$t"
d-i partman-auto/method string regular
d-i partman-auto/choose_recipe select atomic
d-i partman-partitioning/confirm_write_new_label boolean true
d-i partman/choose_partition select finish
d-i partman/confirm boolean true
d-i partman/confirm_nooverwrite boolean true
tasksel tasksel/first multiselect standard, ssh-server
# {{guest_tools}}: the hypervisor's guest tools (open-vm-tools, qemu-guest-agent), or nothing
d-i pkgsel/include string curl {{guest_tools}}
d-i grub-installer/only_debian boolean true
d-i grub-installer/bootdev string default
# {{agent_install}} installs the Updraft agent and its config when the profile names one; then, last, tell the boot
# server this machine is done, so its next boot is from disk
d-i preseed/late_command string in-target sh -c '{{agent_install}}'; wget -q -O /dev/null {{done_url}}
d-i finish-install/reboot_in_progress note
)";

const char* kUbuntuConfig = R"(#cloud-config
# Ubuntu autoinstall: https://canonical-subiquity.readthedocs-hosted.com/en/latest/reference/autoinstall-reference.html
autoinstall:
  version: 1
  identity:
    hostname: {{hostname}}
    username: lab
    # replace with: mkpasswd -m sha-512
    password: "!"
  ssh:
    install-server: true
    allow-pw: false
    authorized-keys: []
  storage:
    layout:
      name: lvm
  packages:
    - curl
  late-commands:
    # the hypervisor's guest tools ({{guest_tools}} may be empty) and the Updraft agent, when the profile names them
    - curtin in-target -- sh -c 'apt-get install -y {{guest_tools}}'
    - curtin in-target -- sh -c '{{agent_install}}'
    # last: tell the boot server this machine is done, so its next boot is from disk
    - curl -fsS {{done_url}} || wget -q -O /dev/null {{done_url}}
)";

const char* kRhelConfig = R"(# Kickstart (Rocky, Alma, Fedora, RHEL): https://pykickstart.readthedocs.io/
text
url --url=https://dl.rockylinux.org/pub/rocky/9/BaseOS/x86_64/os/
lang en_US.UTF-8
keyboard us
timezone UTC --utc
network --bootproto=dhcp --hostname={{hostname}}
rootpw --lock
user --name=lab --groups=wheel --lock
# sshkey --username=lab "ssh-ed25519 AAAA... you@example"
zerombr
# the largest disk only, not a small boot disk next to it (a VM's iPXE disk) or install media
%include /tmp/updraft-disk.ks
autopart
bootloader
reboot
%pre
d=$(lsblk -dbno NAME,SIZE,TYPE | awk '$3 == "disk" {print $2, $1}' | sort -n | tail -n 1 | cut -d " " -f 2)
printf 'ignoredisk --only-use=%s\nclearpart --all --initlabel --drives=%s\n' "$d" "$d" > /tmp/updraft-disk.ks
%end
%packages
@^minimal-environment
curl
%end
# the hypervisor's guest tools ({{guest_tools}} may be empty) and the Updraft agent, when the profile names them
%post
dnf -y install {{guest_tools}} || true
sh -c '{{agent_install}}'
%end
# last: tell the boot server this machine is done, so its next boot is from disk
%post --nochroot
curl -fsS {{done_url}}
%end
)";

// Windows Setup's answer file. {{disk}} is filled in by WinPE (the largest disk); the drivers WinPE loaded are in
// X:\updraft\drivers. FirstLogonCommands run as lab, once, after Setup: guest tools, the agent, then done.
const char* kWindowsConfig = R"(<?xml version="1.0" encoding="utf-8"?>
<!-- Windows Setup answer file: https://learn.microsoft.com/windows-hardware/customize/desktop/unattend/ -->
<unattend xmlns="urn:schemas-microsoft-com:unattend" xmlns:wcm="http://schemas.microsoft.com/WMIConfig/2002/State">
  <settings pass="windowsPE">
    <component name="Microsoft-Windows-International-Core-WinPE" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS">
      <SetupUILanguage><UILanguage>en-US</UILanguage></SetupUILanguage>
      <InputLocale>en-US</InputLocale><SystemLocale>en-US</SystemLocale><UILanguage>en-US</UILanguage><UserLocale>en-US</UserLocale>
    </component>
    <component name="Microsoft-Windows-Setup" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS">
      <DiskConfiguration>
        <Disk wcm:action="add">
          <DiskID>{{disk}}</DiskID>
          <WillWipeDisk>true</WillWipeDisk>
          <CreatePartitions>
            <CreatePartition wcm:action="add"><Order>1</Order><Type>EFI</Type><Size>300</Size></CreatePartition>
            <CreatePartition wcm:action="add"><Order>2</Order><Type>MSR</Type><Size>16</Size></CreatePartition>
            <CreatePartition wcm:action="add"><Order>3</Order><Type>Primary</Type><Extend>true</Extend></CreatePartition>
          </CreatePartitions>
          <ModifyPartitions>
            <ModifyPartition wcm:action="add"><Order>1</Order><PartitionID>1</PartitionID><Format>FAT32</Format><Label>System</Label></ModifyPartition>
            <ModifyPartition wcm:action="add"><Order>2</Order><PartitionID>2</PartitionID></ModifyPartition>
            <ModifyPartition wcm:action="add"><Order>3</Order><PartitionID>3</PartitionID><Format>NTFS</Format><Label>Windows</Label><Letter>C</Letter></ModifyPartition>
          </ModifyPartitions>
        </Disk>
      </DiskConfiguration>
      <ImageInstall>
        <OSImage>
          <InstallFrom><MetaData wcm:action="add"><Key>/IMAGE/NAME</Key><Value>Windows 11 Pro</Value></MetaData></InstallFrom>
          <InstallTo><DiskID>{{disk}}</DiskID><PartitionID>3</PartitionID></InstallTo>
        </OSImage>
      </ImageInstall>
      <UserData>
        <AcceptEula>true</AcceptEula>
        <!-- Microsoft's generic key for Pro: it installs, it does not activate -->
        <ProductKey><Key>VK7JG-NPHTM-C97JM-9MPGT-3V66T</Key><WillShowUI>OnError</WillShowUI></ProductKey>
      </UserData>
    </component>
  </settings>
  <settings pass="offlineServicing">
    <component name="Microsoft-Windows-PnpCustomizationsNonWinPE" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS">
      <DriverPaths><PathAndCredentials wcm:action="add" wcm:keyValue="1"><Path>X:\updraft\drivers</Path></PathAndCredentials></DriverPaths>
    </component>
  </settings>
  <settings pass="specialize">
    <component name="Microsoft-Windows-Shell-Setup" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS">
      <ComputerName>{{hostname}}</ComputerName>
      <TimeZone>UTC</TimeZone>
    </component>
  </settings>
  <settings pass="oobeSystem">
    <component name="Microsoft-Windows-International-Core" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS">
      <InputLocale>en-US</InputLocale><SystemLocale>en-US</SystemLocale><UILanguage>en-US</UILanguage><UserLocale>en-US</UserLocale>
    </component>
    <component name="Microsoft-Windows-Shell-Setup" processorArchitecture="arm64" publicKeyToken="31bf3856ad364e35" language="neutral" versionScope="nonSxS">
      <OOBE>
        <HideEULAPage>true</HideEULAPage><HideOEMRegistrationScreen>true</HideOEMRegistrationScreen>
        <HideOnlineAccountScreens>true</HideOnlineAccountScreens><HideWirelessSetupInOOBE>true</HideWirelessSetupInOOBE>
        <ProtectYourPC>3</ProtectYourPC>
      </OOBE>
      <!-- replace REPLACE-ME (both places) with the lab account's password -->
      <UserAccounts><LocalAccounts><LocalAccount wcm:action="add">
        <Name>lab</Name><Group>Administrators</Group>
        <Password><Value>REPLACE-ME</Value><PlainText>true</PlainText></Password>
      </LocalAccount></LocalAccounts></UserAccounts>
      <AutoLogon><Enabled>true</Enabled><LogonCount>1</LogonCount><Username>lab</Username>
        <Password><Value>REPLACE-ME</Value><PlainText>true</PlainText></Password></AutoLogon>
      <FirstLogonCommands>
        <!-- the hypervisor's guest tools and the Updraft agent, when the profile names them; then, last, tell the
             boot server this machine is done -->
        <SynchronousCommand wcm:action="add"><Order>1</Order><CommandLine>cmd /c {{guest_tools}}</CommandLine></SynchronousCommand>
        <SynchronousCommand wcm:action="add"><Order>2</Order><CommandLine>cmd /c {{agent_install}}</CommandLine></SynchronousCommand>
        <SynchronousCommand wcm:action="add"><Order>3</Order><CommandLine>cmd /c curl.exe -fsS -X POST {{done_url}}</CommandLine></SynchronousCommand>
      </FirstLogonCommands>
    </component>
  </settings>
</unattend>
)";

const char* kProxmoxConfig = R"(# Proxmox VE answer file: https://pve.proxmox.com/wiki/Automated_Installation
# THE DISK NAMED BELOW IS ERASED.
[global]
keyboard = "en-us"
country = "us"
fqdn = "{{hostname}}.lab"
mailto = "root@{{hostname}}.lab"
timezone = "UTC"
# replace with: mkpasswd -m sha-512
root-password-hashed = "!"
# root-ssh-keys = ["ssh-ed25519 AAAA... you"]

[network]
source = "from-dhcp"

[disk-setup]
filesystem = "ext4"
disk-list = ["sda"]

# At the first start: installs the Updraft agent when the profile names one, lets it make VMs, then tells the boot
# server this machine is done
[first-boot]
source = "from-url"
ordering = "fully-up"
url = "{{first_boot_url}}"
)";

const ExampleKind kExamples[] =
{
    {
        "debian",
        "lab01.preseed",
        kDebianConfig,
        "debian-13-linux",
        "debian-13-initrd.gz",
        nullptr,
        ""
    },
    {
        "ubuntu",
        "lab01.user-data",
        kUbuntuConfig,
        "ubuntu-24.04-vmlinuz",
        "ubuntu-24.04-initrd",
        "ubuntu-24.04.1-live-server-amd64.iso",
        ""
    },
    {
        "rhel",
        "lab01.ks",
        kRhelConfig,
        "rocky-9-vmlinuz",
        "rocky-9-initrd.img",
        nullptr,
        "inst.repo=https://dl.rockylinux.org/pub/rocky/9/BaseOS/x86_64/os/"
    },
    {
        "proxmox",
        "lab01.toml",
        kProxmoxConfig,
        "proxmox-9-amd64-vmlinuz",
        "proxmox-9-amd64-initrd.img",
        "proxmox-9-amd64-pxe.iso",
        ""
    },
};

}

ProfilesFile::Example ProfilesFile::example(std::string_view kind, std::string_view arch, std::string_view hypervisor)
{
    if (kind == "windows")
    {
        return windowsExample(arch, hypervisor);
    }

    const auto matches = [&](const ExampleKind& k)
    {
        return kind == k.kind;
    };

    const auto* found = std::find_if(std::begin(kExamples), std::end(kExamples), matches);
    const auto hv = GuestTools::hypervisorFromName(hypervisor);

    if (found == std::end(kExamples) || !Netboot::archFromName(arch) || !hv)
    {
        return {};
    }

    const bool arm = arch == "arm64";
    const std::string fill(64, '0');

    const auto file = [&](const char* name)
    {
        return Json().set("name", ExampleNames::forArch(name, arm, true)).set("sha256", fill);
    };

    Json json;

    // VMware takes static MACs only in 00:50:56:00:00:00-3f:ff:ff
    json.set("mac", *hv == BootProfile::Hypervisor::Vmware ? "00:50:56:00:12:34" : "52:54:00:12:34:56")
        .set("hostname", "lab01");
    json.set("kind", found->kind).set("kernel", file(found->kernel)).set("initrd", file(found->initrd));

    if (found->iso)
    {
        json.set("iso", file(found->iso));
    }

    if (*found->cmdline)
    {
        json.set("cmdline", ExampleNames::forArch(found->cmdline, arm, false));
    }

    if (arm)
    {
        json.set("arch", "arm64");
    }

    if (*hv != BootProfile::Hypervisor::None)
    {
        json.set("hypervisor", std::string(hypervisor));
    }

    json.set("config", std::string("@") + found->configName);

    Json doc;

    doc.set("profiles", Json::Array{ std::move(json) });
    return { doc.dump(2) + "\n", found->configName, ExampleNames::forArch(found->config, arm, false) };
}

ProfilesFile::Example ProfilesFile::windowsExample(std::string_view arch, std::string_view hypervisor)
{
    const auto hv = GuestTools::hypervisorFromName(hypervisor);

    if (!Netboot::archFromName(arch) || !hv)
    {
        return {};
    }

    const bool arm = arch == "arm64";
    Json windowsProfile = ExampleNames::windowsProfile(arm, *hv);

    windowsProfile.set("mac", *hv == BootProfile::Hypervisor::Vmware ? "00:50:56:00:12:34" : "52:54:00:12:34:56")
        .set("hostname", "lab01");

    if (arm)
    {
        windowsProfile.set("arch", "arm64");
    }

    if (*hv != BootProfile::Hypervisor::None)
    {
        windowsProfile.set("hypervisor", std::string(hypervisor));
    }

    windowsProfile.set("config", "@lab01.autounattend.xml");

    Json doc;

    doc.set("profiles", Json::Array{ std::move(windowsProfile) });

    const std::string config =
        arm ? std::string(kWindowsConfig) : base::Text::replaceAll(kWindowsConfig, "\"arm64\"", "\"amd64\"");

    return { doc.dump(2) + "\n", "lab01.autounattend.xml", config };
}

bool ProfilesFile::refuse(std::string* why, std::string text)
{
    if (why)
    {
        *why = std::move(text);
    }

    return false;
}

std::string ProfilesFile::folderOf(const std::string& path)
{
    const std::size_t slash = path.find_last_of("/\\");

    return slash == std::string::npos ? "." : path.substr(0, slash);
}

bool ProfilesFile::read(const std::string& path, Netboot* out, std::string* why)
{
    const auto text = base::Fs::readFile(path, 256 * 1024, why);

    if (!text)
    {
        return false;
    }

    return parse(*text, folderOf(path), out, why);
}

bool ProfilesFile::takeConfig(const std::string& folder, Json* profile, std::string* why)
{
    const std::string config = (*profile)["config"].asString();

    if (!config.starts_with("@"))
    {
        return true;
    }

    const std::string name = config.substr(1);

    if (!Fetch::validName(name))
    {
        return refuse(why, "\"config\": \"@name\" must name a file next to the profiles file");
    }

    const auto body = base::Fs::readFile(folder + "/" + name, Netboot::kMaxConfigBytes + 1, why);

    if (!body)
    {
        return refuse(why, "cannot read " + name);
    }

    profile->set("config", *body);
    return true;
}

bool ProfilesFile::parse(std::string_view json, const std::string& folder, Netboot* out, std::string* why)
{
    auto doc = Json::parse(json);

    if (!doc)
    {
        return refuse(why, "the profiles file is not JSON");
    }

    Json list = doc->isObject() ? (*doc)["profiles"] : *doc;

    if (!list.isArray())
    {
        return refuse(why, "the profiles file must hold a list of profiles");
    }

    Json resolved = Json::Array{};

    for (Json profile : list.array())
    {
        if (!takeConfig(folder, &profile, why))
        {
            return false;
        }

        resolved.push(std::move(profile));
    }

    return Netboot::read(resolved, out, why, true);
}

std::string ProfilesFile::text(const Netboot& n)
{
    return Json().set("profiles", Netboot::toJson(n)).dump(2) + "\n";
}

} // namespace updraft::fleet
