#include "updraft/fleet/Netboot.h"
#include "updraft/fleet/Command.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <set>

namespace updraft::fleet {

using base::Json;

namespace {

struct KindName { BootProfile::Kind k; const char *name; };
const KindName kKinds[] = {{BootProfile::Kind::Ubuntu, "ubuntu"}, {BootProfile::Kind::Debian, "debian"}, {BootProfile::Kind::Rhel, "rhel"},
                           {BootProfile::Kind::Windows, "windows"}, {BootProfile::Kind::Proxmox, "proxmox"}};
struct ArchName { BootProfile::Arch a; const char *name; };
const ArchName kArchs[] = {{BootProfile::Arch::Amd64, "amd64"}, {BootProfile::Arch::Arm64, "arm64"}};
struct HypervisorName { BootProfile::Hypervisor h; const char *name; std::vector<std::string> tools; };
const HypervisorName kHypervisors[] = {{BootProfile::Hypervisor::None, "none", {}},
                                       {BootProfile::Hypervisor::Vmware, "vmware", {"open-vm-tools"}},
                                       {BootProfile::Hypervisor::Qemu, "qemu", {"qemu-guest-agent", "spice-vdagent"}}};

bool reject(std::string *why, const std::string &msg) { if (why) *why = msg; return false; }

bool lowerHex(std::string_view s, std::size_t n)
{
    return s.size() == n && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

// The reader of one profile; each step checks one part and names it in the reason.
class ProfileReader {
public:
    static bool read(const Json &p, std::size_t index, bool typed, BootProfile *out, std::string *why)
    {
        const std::string at = "profile " + std::to_string(index + 1) + ": ";
        if (!p.isObject()) return reject(why, at + "must be an object");
        const auto kind = Netboot::kindFromName(p["kind"].asString());
        out->mac = p["mac"].asString();
        out->hostname = p["hostname"].asString();
        out->cmdline = p["cmdline"].asString();
        out->config = p["config"].asString();
        if (typed) tidy(out);
        if (!p["mac"].isString() || !Netboot::validMac(out->mac)) return reject(why, at + "mac must be lower-case aa:bb:cc:dd:ee:ff");
        if (!p["hostname"].isString() || !Netboot::validHostname(out->hostname)) return reject(why, at + "hostname must be one lower-case DNS label");
        if (!kind) return reject(why, at + "kind must be ubuntu, debian, rhel, windows or proxmox");
        out->kind = *kind;
        if (!(out->windows() ? readWindows(p, typed, at, out, why) : readLinux(p, typed, at, out, why))) return false;
        const bool text = out->config.find('\0') == std::string::npos && base::Text::sanitizeUtf8(out->config) == out->config;
        if (!p["config"].isString() || out->config.empty() || !text) return reject(why, at + "config must be the installer's answer file, as UTF-8 text");
        return readGuest(p, typed, at, out, why);
    }

private:
    static bool readLinux(const Json &p, bool typed, const std::string &at, BootProfile *out, std::string *why)
    {
        for (const char *key : {"bcd", "boot_sdi", "boot_wim", "drivers", "tools"})
            if (p.contains(key)) return reject(why, at + key + " is for windows only");
        if (!file(p, "kernel", typed, &out->kernel) || !file(p, "initrd", typed, &out->initrd)) return reject(why, at + "kernel and initrd must name a file and its sha256");
        if (!readIso(p, typed, out)) return reject(why, at + (out->needsIso() ? Netboot::kindName(out->kind) + " needs the iso and its sha256" : "iso is for ubuntu and proxmox only"));
        if (p.contains("cmdline") && (!p["cmdline"].isString() || !Netboot::validCmdline(out->cmdline)))
            return reject(why, at + "cmdline must be plain printable text without quotes, $, ;, |, &, # or backslashes");
        return true;
    }

    // WinPE's three files from the ISO, the drivers it loads (each pinned), and an optional .zip of guest tools.
    static bool readWindows(const Json &p, bool typed, const std::string &at, BootProfile *out, std::string *why)
    {
        for (const char *key : {"kernel", "initrd", "iso", "cmdline"})
            if (p.contains(key)) return reject(why, at + key + " is not used by windows (it boots bcd, boot_sdi and boot_wim)");
        if (!file(p, "bcd", typed, &out->bcd) || !file(p, "boot_sdi", typed, &out->bootSdi) || !file(p, "boot_wim", typed, &out->bootWim))
            return reject(why, at + "windows needs bcd, boot_sdi and boot_wim, each a file and its sha256");
        if (!readDrivers(p, typed, out)) return reject(why, at + "drivers must list at most 64 driver files (.inf, .sys, .cat, .dll, .exe), each with its sha256, no name twice");
        if (p.contains("tools") && (!file(p, "tools", typed, &out->tools) || !out->tools.name.ends_with(".zip")))
            return reject(why, at + "tools must name a .zip of guest tools and its sha256");
        return true;
    }

    // WinPE gets every driver file under its own name in one folder, so a name appears once.
    static bool readDrivers(const Json &p, bool typed, BootProfile *out)
    {
        if (!p.contains("drivers")) return true;
        const Json &list = p["drivers"];
        if (!list.isArray() || list.size() > Netboot::kMaxDrivers) return false;
        std::set<std::string> names;
        for (const Json &d : list.array()) {
            FileRef f;
            Json holder;
            holder.set("f", d);
            if (!file(holder, "f", typed, &f) || !Netboot::driverFile(f.name) || !names.insert(base::Text::lower(f.name)).second) return false;
            out->drivers.push_back(std::move(f));
        }
        return true;
    }

    // The machine's architecture and hypervisor, its guest tools and the agent package to install with it.
    static bool readGuest(const Json &p, bool typed, const std::string &at, BootProfile *out, std::string *why)
    {
        const auto arch = Netboot::archFromName(p.contains("arch") ? p["arch"].asString() : "amd64");
        const auto hv = GuestTools::hypervisorFromName(p.contains("hypervisor") ? p["hypervisor"].asString() : "none");
        if (!arch) return reject(why, at + "arch must be amd64 or arm64");
        if (!hv) return reject(why, at + "hypervisor must be none, vmware or qemu");
        out->arch = *arch;
        out->hypervisor = *hv;
        out->guestTools = *hv != BootProfile::Hypervisor::None;
        if (p.contains("guest_tools") && !p["guest_tools"].isBool()) return reject(why, at + "guest_tools must be true or false");
        if (p.contains("guest_tools")) out->guestTools = p["guest_tools"].asBool();
        if (!p.contains("agent")) return true;
        if (!file(p, "agent", typed, &out->agent) || !Netboot::agentPackage(out->agent.name, out->kind))
            return reject(why, at + (out->windows() ? "agent must name the agent's .zip or .msi and its sha256" : "agent must name the agent's .deb or .rpm and its sha256"));
        return true;
    }

    static void tidy(BootProfile *out)
    {
        std::replace(out->mac.begin(), out->mac.end(), '-', ':');
        out->mac = base::Text::lower(out->mac);
        out->hostname = base::Text::lower(out->hostname);
    }

    static bool file(const Json &p, const char *key, bool typed, FileRef *out)
    {
        const Json &f = p[key];
        if (!f.isObject() || !f["name"].isString() || !f["sha256"].isString()) return false;
        *out = {f["name"].asString(), f["sha256"].asString()};
        if (typed) out->sha256 = base::Text::lower(out->sha256);
        return Fetch::validName(out->name) && lowerHex(out->sha256, 64);
    }

    static bool readIso(const Json &p, bool typed, BootProfile *out)
    {
        if (!p.contains("iso")) return !out->needsIso();
        return out->needsIso() && file(p, "iso", typed, &out->iso);
    }
};

Json fileJson(const FileRef &f)
{
    Json o;
    return o.set("name", f.name).set("sha256", f.sha256);
}

void windowsJson(const BootProfile &p, Json *o)
{
    o->set("bcd", fileJson(p.bcd)).set("boot_sdi", fileJson(p.bootSdi)).set("boot_wim", fileJson(p.bootWim));
    if (!p.drivers.empty()) {
        Json list = Json::Array{};
        for (const FileRef &f : p.drivers) list.push(fileJson(f));
        o->set("drivers", std::move(list));
    }
    if (!p.tools.empty()) o->set("tools", fileJson(p.tools));
}

} // namespace

std::string Netboot::kindName(BootProfile::Kind k)
{
    for (const auto &e : kKinds)
        if (e.k == k) return e.name;
    return {};
}

std::optional<BootProfile::Kind> Netboot::kindFromName(std::string_view name)
{
    for (const auto &e : kKinds)
        if (name == e.name) return e.k;
    return std::nullopt;
}

std::string Netboot::archName(BootProfile::Arch a)
{
    for (const auto &e : kArchs)
        if (e.a == a) return e.name;
    return {};
}

std::optional<BootProfile::Arch> Netboot::archFromName(std::string_view name)
{
    for (const auto &e : kArchs)
        if (name == e.name) return e.a;
    return std::nullopt;
}

bool Netboot::agentPackage(std::string_view name, BootProfile::Kind kind)
{
    if (!Fetch::validName(name)) return false;
    if (kind == BootProfile::Kind::Windows) return name.ends_with(".zip") || name.ends_with(".msi");
    return name.ends_with(".deb") || (kind != BootProfile::Kind::Proxmox && name.ends_with(".rpm"));
}

bool Netboot::driverFile(std::string_view name)
{
    const std::string lower = base::Text::lower(std::string(name));
    for (const char *ext : {".inf", ".sys", ".cat", ".dll", ".exe"})
        if (lower.ends_with(ext)) return Fetch::validName(name);
    return false;
}

std::vector<std::string> GuestTools::packages(BootProfile::Hypervisor h)
{
    for (const auto &e : kHypervisors)
        if (e.h == h) return e.tools;
    return {};
}

std::string GuestTools::hypervisorName(BootProfile::Hypervisor h)
{
    for (const auto &e : kHypervisors)
        if (e.h == h) return e.name;
    return {};
}

std::optional<BootProfile::Hypervisor> GuestTools::hypervisorFromName(std::string_view name)
{
    for (const auto &e : kHypervisors)
        if (name == e.name) return e.h;
    return std::nullopt;
}

bool Netboot::validMac(std::string_view mac)
{
    if (mac.size() != 17) return false;
    for (std::size_t i = 0; i < mac.size(); ++i) {
        const bool colon = i % 3 == 2;
        if (colon != (mac[i] == ':')) return false;
        if (!colon && !lowerHex(mac.substr(i, 1), 1)) return false;
    }
    return true;
}

bool Netboot::validHostname(std::string_view name)
{
    const auto ok = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; };
    return !name.empty() && name.size() <= 63 && name.front() != '-' && name.back() != '-' && std::all_of(name.begin(), name.end(), ok);
}

bool Netboot::validCmdline(std::string_view cmdline)
{
    constexpr std::string_view banned = "\"'`\\$;|&#";
    const auto ok = [&](char c) { return c >= 0x20 && c <= 0x7e && banned.find(c) == std::string_view::npos; };
    return cmdline.size() <= kMaxCmdline && std::all_of(cmdline.begin(), cmdline.end(), ok);
}

Json Netboot::toJson(const Netboot &n)
{
    Json list = Json::Array{};
    for (const BootProfile &p : n.profiles) {
        Json o;
        o.set("mac", p.mac).set("hostname", p.hostname).set("kind", kindName(p.kind));
        if (p.windows()) windowsJson(p, &o);
        else o.set("kernel", fileJson(p.kernel)).set("initrd", fileJson(p.initrd));
        o.set("config", p.config);
        if (!p.iso.empty()) o.set("iso", fileJson(p.iso));
        if (!p.cmdline.empty()) o.set("cmdline", p.cmdline);
        if (p.arch != BootProfile::Arch::Amd64) o.set("arch", archName(p.arch));
        if (p.hypervisor != BootProfile::Hypervisor::None) o.set("hypervisor", GuestTools::hypervisorName(p.hypervisor));
        if (p.guestTools != (p.hypervisor != BootProfile::Hypervisor::None)) o.set("guest_tools", p.guestTools);
        if (!p.agent.empty()) o.set("agent", fileJson(p.agent));
        list.push(std::move(o));
    }
    return list;
}

bool Netboot::read(const Json &profiles, Netboot *out, std::string *why, bool typed)
{
    if (!profiles.isArray() || profiles.size() > kMaxProfiles) return reject(why, "netboot must list at most 64 profiles");
    Netboot n;
    std::set<std::string> macs, names;
    std::size_t configBytes = 0;
    for (const Json &p : profiles.array()) {
        BootProfile b;
        if (!ProfileReader::read(p, n.profiles.size(), typed, &b, why)) return false;
        if (!macs.insert(b.mac).second) return reject(why, "netboot lists " + b.mac + " twice");
        if (!names.insert(b.hostname).second) return reject(why, "netboot names " + b.hostname + " twice");
        configBytes += b.config.size();
        n.profiles.push_back(std::move(b));
    }
    if (configBytes > kMaxConfigBytes) return reject(why, "netboot configs must total at most 32 KiB");
    *out = std::move(n);
    return true;
}

} // namespace updraft::fleet

namespace updraft::fleet {

namespace {

const char *kDebianConfig = R"(# Debian preseed: https://www.debian.org/releases/stable/example-preseed.txt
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

const char *kUbuntuConfig = R"(#cloud-config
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

const char *kRhelConfig = R"(# Kickstart (Rocky, Alma, Fedora, RHEL): https://pykickstart.readthedocs.io/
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
const char *kWindowsConfig = R"(<?xml version="1.0" encoding="utf-8"?>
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

const char *kProxmoxConfig = R"(# Proxmox VE answer file: https://pve.proxmox.com/wiki/Automated_Installation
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

struct ExampleKind { const char *kind, *configName, *config, *kernel, *initrd, *iso, *cmdline; };
const ExampleKind kExamples[] = {
    {"debian", "lab01.preseed", kDebianConfig, "debian-13-linux", "debian-13-initrd.gz", nullptr, ""},
    {"ubuntu", "lab01.user-data", kUbuntuConfig, "ubuntu-24.04-vmlinuz", "ubuntu-24.04-initrd", "ubuntu-24.04.1-live-server-amd64.iso", ""},
    {"rhel", "lab01.ks", kRhelConfig, "rocky-9-vmlinuz", "rocky-9-initrd.img", nullptr,
     "inst.repo=https://dl.rockylinux.org/pub/rocky/9/BaseOS/x86_64/os/"},
    {"proxmox", "lab01.toml", kProxmoxConfig, "proxmox-9-amd64-vmlinuz", "proxmox-9-amd64-initrd.img", "proxmox-9-amd64-pxe.iso", ""},
};

class ExampleNames {
public:
    static std::string forArch(const std::string &text, bool arm, bool fileName);
    static Json windowsProfile(bool arm, BootProfile::Hypervisor hv);
};

std::string folderOf(const std::string &path)
{
    const std::size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? "." : path.substr(0, slash);
}

} // namespace

bool ProfilesFile::read(const std::string &path, Netboot *out, std::string *why)
{
    const auto text = base::Fs::readFile(path, 256 * 1024, why);
    if (!text) return false;
    return parse(*text, folderOf(path), out, why);
}

bool ProfilesFile::parse(std::string_view json, const std::string &folder, Netboot *out, std::string *why)
{
    auto doc = Json::parse(json);
    if (!doc) return reject(why, "the profiles file is not JSON");
    Json list = doc->isObject() ? (*doc)["profiles"] : *doc;
    if (!list.isArray()) return reject(why, "the profiles file must hold a list of profiles");
    Json resolved = Json::Array{};
    for (Json p : list.array()) {
        const std::string config = p["config"].asString();
        if (config.starts_with("@")) {
            const std::string name = config.substr(1);
            if (!Fetch::validName(name)) return reject(why, "\"config\": \"@name\" must name a file next to the profiles file");
            const auto body = base::Fs::readFile(folder + "/" + name, Netboot::kMaxConfigBytes + 1, why);
            if (!body) return reject(why, "cannot read " + name);
            p.set("config", *body);
        }
        resolved.push(std::move(p));
    }
    return Netboot::read(resolved, out, why, true);
}

// arm64 starters name arm64 files and mirrors: "debian-13-linux" becomes "debian-13-arm64-linux", x86_64 aarch64.
std::string ExampleNames::forArch(const std::string &text, bool arm, bool fileName)
{
    if (!arm) return text;
    if (!fileName) return base::Text::replaceAll(text, "x86_64", "aarch64");
    if (text.find("amd64") != std::string::npos) return base::Text::replaceAll(text, "amd64", "arm64");
    const std::size_t dash = text.find_last_of('-');
    return dash == std::string::npos ? text + "-arm64" : text.substr(0, dash) + "-arm64" + text.substr(dash);
}

// WinPE's files from the ISO, the network driver for the hypervisor's card (virtio-win's NetKVM, VMware's vmxnet3) and
// a .zip of its guest tools.
Json ExampleNames::windowsProfile(bool arm, BootProfile::Hypervisor hv)
{
    const std::string fill(64, '0');
    const auto file = [&](const std::string &name) { return Json().set("name", forArch(name, arm, true)).set("sha256", fill); };
    Json p;
    p.set("kind", "windows").set("bcd", file("win11-24h2-amd64-bcd")).set("boot_sdi", file("win11-24h2-amd64-boot.sdi"))
        .set("boot_wim", file("win11-24h2-amd64-boot.wim"));
    std::vector<std::string> drivers;
    if (hv == BootProfile::Hypervisor::Qemu) drivers = {"netkvm.inf", "netkvm.sys", "netkvm.cat", "netkvmco.exe", "netkvmp.exe"};
    if (hv == BootProfile::Hypervisor::Vmware) drivers = {"vmxnet3.inf", "vmxnet3.sys", "vmxnet3.cat"};
    Json list = Json::Array{};
    for (const std::string &d : drivers) list.push(Json().set("name", d).set("sha256", fill));
    if (!drivers.empty()) p.set("drivers", std::move(list));
    if (hv != BootProfile::Hypervisor::None) p.set("tools", file("updraft-tools-" + GuestTools::hypervisorName(hv) + ".zip"));
    return p;
}

ProfilesFile::Example ProfilesFile::example(std::string_view kind, std::string_view arch, std::string_view hypervisor)
{
    if (kind == "windows") return windowsExample(arch, hypervisor);
    const auto *e = std::find_if(std::begin(kExamples), std::end(kExamples), [&](const ExampleKind &k) { return kind == k.kind; });
    const auto hv = GuestTools::hypervisorFromName(hypervisor);
    if (e == std::end(kExamples) || !Netboot::archFromName(arch) || !hv) return {};
    const bool arm = arch == "arm64";
    const std::string fill(64, '0');
    const auto file = [&](const char *name) { return Json().set("name", ExampleNames::forArch(name, arm, true)).set("sha256", fill); };
    Json p;
    // VMware takes static MACs only in 00:50:56:00:00:00-3f:ff:ff
    p.set("mac", *hv == BootProfile::Hypervisor::Vmware ? "00:50:56:00:12:34" : "52:54:00:12:34:56").set("hostname", "lab01");
    p.set("kind", e->kind).set("kernel", file(e->kernel)).set("initrd", file(e->initrd));
    if (e->iso) p.set("iso", file(e->iso));
    if (*e->cmdline) p.set("cmdline", ExampleNames::forArch(e->cmdline, arm, false));
    if (arm) p.set("arch", "arm64");
    if (*hv != BootProfile::Hypervisor::None) p.set("hypervisor", std::string(hypervisor));
    p.set("config", std::string("@") + e->configName);
    Json doc;
    doc.set("profiles", Json::Array{std::move(p)});
    return {doc.dump(2) + "\n", e->configName, ExampleNames::forArch(e->config, arm, false)};
}

} // namespace updraft::fleet

namespace updraft::fleet {

ProfilesFile::Example ProfilesFile::windowsExample(std::string_view arch, std::string_view hypervisor)
{
    const auto hv = GuestTools::hypervisorFromName(hypervisor);
    if (!Netboot::archFromName(arch) || !hv) return {};
    const bool arm = arch == "arm64";
    Json p = ExampleNames::windowsProfile(arm, *hv);
    p.set("mac", *hv == BootProfile::Hypervisor::Vmware ? "00:50:56:00:12:34" : "52:54:00:12:34:56").set("hostname", "lab01");
    if (arm) p.set("arch", "arm64");
    if (*hv != BootProfile::Hypervisor::None) p.set("hypervisor", std::string(hypervisor));
    p.set("config", "@lab01.autounattend.xml");
    Json doc;
    doc.set("profiles", Json::Array{std::move(p)});
    const std::string config = arm ? std::string(kWindowsConfig) : base::Text::replaceAll(kWindowsConfig, "\"arm64\"", "\"amd64\"");
    return {doc.dump(2) + "\n", "lab01.autounattend.xml", config};
}

} // namespace updraft::fleet
