#include "updraft/agent/VmHost.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <filesystem>
#include <system_error>

namespace updraft::agent {

using base::Fs;
using base::Text;

namespace {

const char *const kBootImage = "updraft-boot.img";
const char *const kBootDescriptor = "updraft-boot.vmdk";

// Fusion's guest types for vmcli -c, by guest and architecture.
struct GuestType { const char *guest, *arm64, *amd64; };
const GuestType kGuestTypes[] = {
    {"debian", "arm-debian12-64", "debian12-64"},
    {"ubuntu", "arm-ubuntu-64", "ubuntu-64"},
    {"rhel", "arm-rhel9-64", "rhel9-64"},
    {"windows", "arm-windows11-64", "windows11-64"},
    {"other", "arm-other6xlinux-64", "other6xlinux-64"},
};

std::string lastLine(const std::string &text)
{
    const std::string t = Text::trimmed(text);
    const std::size_t nl = t.find_last_of('\n');
    return nl == std::string::npos ? t : t.substr(nl + 1);
}

} // namespace

VmHost::Exec VmHost::processExec(int timeoutMs)
{
    return [timeoutMs](const std::string &program, const std::vector<std::string> &args) {
        base::Process::Options o;
        o.timeoutMs = timeoutMs;
        o.mergeStderr = false;
        o.captureStderr = true;
        o.stopAtExit = true;   // vmrun start leaves the VM's process holding its pipes
        return base::Process::run(program, args, o);
    };
}

std::string VmHost::failure(const std::string &what, const base::Process::Outcome &o)
{
    if (!o.started) return what + ": could not start (" + o.error + ")";
    if (o.timedOut) return what + ": timed out";
    const std::string said = lastLine(o.errorOutput.empty() ? o.output : o.errorOutput);
    return what + ": exit " + std::to_string(o.exitCode) + (said.empty() ? "" : " (" + Text::leftUtf16(said, 300) + ")");
}

// ---------------------------------------------------------------- Fusion

std::string FusionHost::guestType(const fleet::VmSpec &s)
{
    for (const GuestType &g : kGuestTypes)
        if (s.guest == g.guest) return s.arch == "arm64" ? g.arm64 : g.amd64;
    return s.arch == "arm64" ? "arm-other6xlinux-64" : "other6xlinux-64";
}

std::string FusionHost::vmxPath(const std::string &dir, const std::string &name)
{
    return Fs::utf8(Fs::path(dir) / (name + ".vmwarevm") / (name + ".vmx"));
}

std::vector<std::pair<std::string, std::string>> FusionHost::entries(const VmCreate &c, bool fromSpec)
{
    std::vector<std::pair<std::string, std::string>> e;
    const fleet::VmEntry &v = c.entry;
    if (fromSpec) {
        e.insert(e.end(), {{"memsize", std::to_string(v.spec->memoryMib)}, {"numvcpus", std::to_string(v.spec->cpus)}, {"firmware", "efi"},
                           {"nvme0.present", "TRUE"}, {"nvme0:0.present", "TRUE"}, {"nvme0:0.fileName", v.name + ".vmdk"}});
    }
    // Windows on arm64 has no e1000e driver, and iPXE and wimboot are not signed for Secure Boot
    const bool windows = fromSpec && v.spec->guest == "windows";
    if (windows) e.push_back({"uefi.secureBoot.enabled", "FALSE"});
    const std::string &net = c.network.fusion;
    const bool custom = net.starts_with("vmnet");
    e.insert(e.end(), {{"ethernet0.present", "TRUE"}, {"ethernet0.virtualDev", windows ? "vmxnet3" : "e1000e"},
                       {"ethernet0.connectionType", custom ? "custom" : net}});
    if (custom) e.push_back({"ethernet0.vnet", net});
    e.insert(e.end(), {{"ethernet0.addressType", "static"}, {"ethernet0.address", v.mac}});
    if (!c.bootDisk.empty())
        e.insert(e.end(), {{"sata0.present", "TRUE"}, {"sata0:0.present", "TRUE"}, {"sata0:0.fileName", kBootDescriptor}});
    return e;
}

std::string FusionHost::flatDescriptor(const std::string &imageFile, std::int64_t bytes)
{
    const std::int64_t sectors = (bytes + 511) / 512;
    return "# Disk DescriptorFile\nversion=1\nCID=fffffffe\nparentCID=ffffffff\ncreateType=\"monolithicFlat\"\n\n"
           "RW " + std::to_string(sectors) + " FLAT \"" + imageFile + "\" 0\n\n"
           "ddb.adapterType = \"lsilogic\"\nddb.virtualHWVersion = \"21\"\n";
}

std::string FusionHost::macFrom(const std::string &vmxText)
{
    for (const std::string &line : Text::split(vmxText, '\n')) {
        const std::string t = Text::trimmed(line);
        if (!t.starts_with("ethernet0.address ") && !t.starts_with("ethernet0.address=")) continue;
        const std::size_t q1 = t.find('"'), q2 = t.rfind('"');
        if (q1 != std::string::npos && q2 > q1) return Text::lower(t.substr(q1 + 1, q2 - q1 - 1));
    }
    return {};
}

std::string FusionHost::set(const std::string &vmx, const std::string &key, const std::string &value)
{
    const auto o = m_exec(m_vmcli, {vmx, "ConfigParams", "SetEntry", key, value});
    return o.ok() ? std::string() : failure("vmcli ConfigParams SetEntry " + key, o);
}

// The raw image sits in the VM's folder behind a flat descriptor, so Fusion attaches it as a SATA disk.
std::string FusionHost::attachBootDisk(const std::string &vmx, const std::string &image)
{
    const auto dir = Fs::path(vmx).parent_path();
    std::error_code ec;
    std::filesystem::copy_file(Fs::path(image), dir / kBootImage, std::filesystem::copy_options::overwrite_existing, ec);
    const auto size = std::filesystem::file_size(dir / kBootImage, ec);
    if (ec) return "cannot copy the boot disk into the VM's folder: " + ec.message();
    if (!Fs::writeFileAtomic(Fs::utf8(dir / kBootDescriptor), flatDescriptor(kBootImage, std::int64_t(size)))) return "cannot write the boot disk's descriptor";
    return {};
}

VmCreated FusionHost::create(const VmCreate &c)
{
    const fleet::VmEntry &v = c.entry;
    const std::string vmx = vmxPath(c.dir, v.name), bundle = Fs::utf8(Fs::path(vmx).parent_path());
    if (Fs::existsAny(bundle)) return {{}, {}, "exists", vmx + " is already there"};
    base::Process::Outcome o;
    if (v.spec) {
        // vmcli writes NAME.vmx into the folder it is given, so it gets the bundle; a bundle it left half made is
        // removed (it was not there before: "exists" above).
        o = m_exec(m_vmcli, {"VM", "Create", "-n", v.name, "-d", bundle, "-c", guestType(*v.spec)});
        if (!o.ok() || !Fs::existsAny(vmx)) {
            std::error_code ec;
            std::filesystem::remove_all(Fs::path(bundle), ec);
            return {{}, {}, "tool", !o.ok() ? failure("vmcli VM Create", o) : "vmcli VM Create made no " + vmx};
        }
        const std::string disk = Fs::utf8(Fs::path(vmx).parent_path() / (v.name + ".vmdk"));
        std::error_code ec;
        std::filesystem::remove(Fs::path(disk), ec);   // VM Create's own 20 GB disk, which the .vmx does not use: made to size below
        o = m_exec(m_vmcli, {vmx, "Disk", "Create", "-f", disk, "-a", "lsilogic", "-s", std::to_string(v.spec->diskGib) + "GB", "-t", "0"});
        if (!o.ok()) return {vmx, {}, "tool", failure("vmcli Disk Create", o)};
    } else {
        Fs::makeDirs(Fs::utf8(Fs::path(vmx).parent_path()));
        o = m_exec(m_vmrun, {"-T", "fusion", "clone", c.templateRef, vmx, "full", "-cloneName=" + v.name});
        if (!o.ok()) return {{}, {}, "tool", failure("vmrun clone", o)};
    }
    if (!c.bootDisk.empty())
        if (const std::string why = attachBootDisk(vmx, c.bootDisk); !why.empty()) return {vmx, {}, "tool", why};
    for (const auto &[key, value] : entries(c, bool(v.spec)))
        if (const std::string why = set(vmx, key, value); !why.empty()) return {vmx, {}, "tool", why};
    return {vmx, macFrom(Fs::readFile(vmx, 1 << 20).value_or("")), {}, {}};
}

std::string FusionHost::start(const std::string &vmx)
{
    const auto o = m_exec(m_vmrun, {"-T", "fusion", "start", vmx, "nogui"});
    return o.ok() ? std::string() : failure("vmrun start", o);
}

std::string FusionHost::stop(const std::string &vmx)
{
    const auto o = m_exec(m_vmrun, {"-T", "fusion", "stop", vmx, "hard"});
    return o.ok() ? std::string() : failure("vmrun stop", o);
}

// Stopped first (an error there means it was not running); then Fusion deletes the VM and its files.
// deleteVM removes the files the .vmx names; the bundle was made by create for this VM alone, so what is left in it
// (logs, a half-made disk) goes with it.
std::string FusionHost::remove(const std::string &vmx)
{
    (void)m_exec(m_vmrun, {"-T", "fusion", "stop", vmx, "hard"});
    const auto o = m_exec(m_vmrun, {"-T", "fusion", "deleteVM", vmx});
    if (!o.ok()) return failure("vmrun deleteVM", o);
    const std::filesystem::path bundle = Fs::path(vmx).parent_path();
    std::error_code ec;
    if (bundle.extension() == ".vmwarevm") std::filesystem::remove_all(bundle, ec);
    return ec ? "deleted, but the folder stays: " + ec.message() : std::string();
}

// ---------------------------------------------------------------- UTM

// The boot image's file reference is made before "tell": inside it, UTM would be asked to resolve it and cannot.
const char *const UtmHost::kCreate = R"(on run argv
set {vmName, vmArch, vmMemory, vmCores, diskMib, netMode, bridgeIf, vmMac, bootImage, vmGuest} to argv
if bootImage is not "" then set bootFile to POSIX file bootImage
tell application "UTM"
if vmGuest is "windows" then
set driveList to {{interface:NVMe, removable:false, guest size:(diskMib as integer)}}
else
set driveList to {{removable:false, guest size:(diskMib as integer)}}
end if
if bootImage is not "" then set end of driveList to {removable:false, source:bootFile}
if netMode is "shared" then
set nic to {mode:shared, address:vmMac}
else if netMode is "host" then
set nic to {mode:host, address:vmMac}
else
set nic to {mode:bridged, address:vmMac, host interface:bridgeIf}
end if
set vm to make new virtual machine with properties {backend:qemu, configuration:{name:vmName, architecture:vmArch, memory:(vmMemory as integer), cpu cores:(vmCores as integer), drives:driveList, network interfaces:{nic}}}
set cfg to configuration of vm
if vmGuest is "windows" then
set displays of cfg to {{hardware:"virtio-ramfb"}}
update configuration of vm with cfg
set cfg to configuration of vm
end if
return (id of vm) & " " & (address of item 1 of network interfaces of cfg)
end tell
end run)";

const char *const UtmHost::kClone = R"(on run argv
set {templateName, vmName, netMode, bridgeIf, vmMac, bootImage} to argv
if bootImage is not "" then set bootFile to POSIX file bootImage
tell application "UTM"
set vm to duplicate virtual machine named templateName with properties {configuration:{name:vmName}}
set cfg to configuration of vm
set nics to network interfaces of cfg
set address of item 1 of nics to vmMac
if netMode is "shared" then
set mode of item 1 of nics to shared
else if netMode is "host" then
set mode of item 1 of nics to host
else
set mode of item 1 of nics to bridged
set host interface of item 1 of nics to bridgeIf
end if
set network interfaces of cfg to nics
if bootImage is not "" then
set driveList to drives of cfg
set end of driveList to {removable:false, source:bootFile}
set drives of cfg to driveList
end if
update configuration of vm with cfg
set cfg to configuration of vm
return (id of vm) & " " & (address of item 1 of network interfaces of cfg)
end tell
end run)";

const char *const UtmHost::kStart = R"(on run argv
tell application "UTM" to start virtual machine id (item 1 of argv)
end run)";

const char *const UtmHost::kStop = R"(on run argv
tell application "UTM" to stop virtual machine id (item 1 of argv) by force
end run)";

const char *const UtmHost::kDelete = R"(on run argv
tell application "UTM"
set vm to virtual machine id (item 1 of argv)
if status of vm is not stopped then stop vm by force
delete vm
end tell
end run)";

std::vector<std::string> UtmHost::scriptArgs(const char *script, const std::vector<std::string> &values)
{
    std::vector<std::string> a;
    for (const std::string &line : Text::split(script, '\n')) a.insert(a.end(), {"-e", line});
    a.insert(a.end(), values.begin(), values.end());
    return a;
}

std::pair<std::string, std::string> UtmHost::networkValues(const AgentConfig::Vms::Network &n)
{
    if (n.utm.starts_with("bridged:")) return {"bridged", n.utm.substr(8)};
    return {n.utm, ""};
}

std::vector<std::string> UtmHost::createValues(const VmCreate &c)
{
    const fleet::VmEntry &v = c.entry;
    const auto [mode, bridge] = networkValues(c.network);
    if (!v.spec) return {c.templateRef, v.name, mode, bridge, v.mac, c.bootDisk};
    const fleet::VmSpec &s = *v.spec;
    return {v.name, s.arch == "arm64" ? "aarch64" : "x86_64", std::to_string(s.memoryMib), std::to_string(s.cpus),
            std::to_string(s.diskGib * 1024), mode, bridge, v.mac, c.bootDisk, s.guest};
}

// "<id> <mac>" on success; macOS's -1743 means the owner has not let the agent control UTM (Privacy & Security, Automation).
VmCreated UtmHost::created(const base::Process::Outcome &o, const std::string &what) const
{
    if (!o.ok()) {
        const bool denied = Text::contains(o.errorOutput, "-1743") || Text::contains(o.errorOutput, "Not authorized to send Apple events");
        return {{}, {}, denied ? "automation" : "tool", denied ? "macOS has not allowed this agent to control UTM (System Settings, Privacy & Security, Automation)"
                                                              : failure(what, o)};
    }
    const std::vector<std::string> parts = Text::split(Text::trimmed(o.output), ' ');
    if (parts.size() != 2 || parts[0].empty()) return {{}, {}, "tool", what + ": UTM did not say which VM it made"};
    return {parts[0], Text::lower(parts[1]), {}, {}};
}

VmCreated UtmHost::create(const VmCreate &c)
{
    const bool spec = bool(c.entry.spec);
    return created(m_exec(m_osascript, scriptArgs(spec ? kCreate : kClone, createValues(c))), spec ? "UTM make new virtual machine" : "UTM duplicate");
}

std::string UtmHost::simple(const char *script, const std::string &id, const std::string &what)
{
    const VmCreated r = created(m_exec(m_osascript, scriptArgs(script, {id})), what);
    if (r.code == "automation") return r.error;
    if (r.code == "tool" && !Text::contains(r.error, "did not say")) return r.error;
    return {};
}

std::string UtmHost::start(const std::string &id) { return simple(kStart, id, "UTM start"); }
std::string UtmHost::stop(const std::string &id) { return simple(kStop, id, "UTM stop"); }
std::string UtmHost::remove(const std::string &id) { return simple(kDelete, id, "UTM delete"); }

} // namespace updraft::agent
