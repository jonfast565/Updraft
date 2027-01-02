#include "updraft/vm_hosts/UtmHost.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/vm_hosts/VmCreate.h"
#include "updraft/vm_hosts/VmCreated.h"
#include "updraft/vm_hosts/VmOther.h"
#include "updraft/vm_hosts/VmPower.h"
#include "updraft/vm_hosts/VmSource.h"

#include <algorithm>
#include <functional>
#include <memory>

namespace updraft::vm_hosts
{

using base::Fs;
using base::Text;

// UTM 4.7's scripting dictionary and utmctl have no snapshot command. Its disk images could take one with qemu-img only
// behind its back: scripting does not say where they are, UTM's program has file.locking=off among its QEMU options (so
// QEMU's lock may not stop a write under a running VM), and the qemu-img in it is a library. See docs/vms.md.
std::string UtmHost::snapshotsUnsupported() const
{
    return "UTM has no snapshot command for scripts, and changing its disk files directly is not safe";
}

// The boot image's file reference is made before "tell": inside it, UTM would be asked to resolve it and cannot.
const char* const UtmHost::kCreate = R"(on run argv
set {vmName, vmArch, vmMemory, vmCores, diskMib, netMode, bridgeIf, vmMac, bootImage, vmGuest, diskImage} to argv
if bootImage is not "" then set bootFile to POSIX file bootImage
if diskImage is not "" then set diskFile to POSIX file diskImage
tell application "UTM"
if vmGuest is "windows" and diskImage is not "" then
set driveList to {{interface:NVMe, removable:false, source:diskFile}}
else if diskImage is not "" then
set driveList to {{removable:false, source:diskFile}}
else if vmGuest is "windows" then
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

const char* const UtmHost::kClone = R"(on run argv
set {templateName, vmName, netMode, bridgeIf, vmMac, bootImage, sourceId, dropBoot} to argv
if bootImage is not "" then set bootFile to POSIX file bootImage
with timeout of 7200 seconds
tell application "UTM"
if sourceId is not "" then
set original to virtual machine id sourceId
else
set original to virtual machine named templateName
end if
set known to id of every virtual machine
duplicate original with properties {configuration:{name:vmName}}
set newId to ""
repeat with m in (get every virtual machine)
if known does not contain (id of m) and name of m is vmName then set newId to id of m
end repeat
if newId is "" then error "the copy is not there"
set vm to virtual machine id newId
try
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
set driveList to drives of cfg
if dropBoot is "yes" and (count of driveList) is 2 then set driveList to {item 1 of driveList}
if bootImage is not "" then set end of driveList to {removable:false, source:bootFile}
if bootImage is not "" or dropBoot is "yes" then set drives of cfg to driveList
update configuration of vm with cfg
set cfg to configuration of vm
on error why
delete vm
error why
end try
return newId & " " & (address of item 1 of network interfaces of cfg)
end tell
end timeout
end run)";

// "<status> <size of all its disks' files in MiB>". UTM does not tell the size the guest sees.
const char* const UtmHost::kLook = R"(on run argv
tell application "UTM"
set vm to virtual machine id (item 1 of argv)
set state to "other"
if status of vm is stopped then set state to "stopped"
if status of vm is started then set state to "started"
if status of vm is paused then set state to "paused"
set whole to 0
set cfg to configuration of vm
repeat with d in drives of cfg
if not (removable of d) then set whole to whole + (host size of d)
end repeat
return state & " " & whole
end tell
end run)";

const char* const UtmHost::kStart = R"(on run argv
tell application "UTM" to start virtual machine id (item 1 of argv)
end run)";

const char* const UtmHost::kStop = R"(on run argv
tell application "UTM" to stop virtual machine id (item 1 of argv) by force
end run)";

const char* const UtmHost::kShutDown = R"(on run argv
tell application "UTM" to stop virtual machine id (item 1 of argv) by request
end run)";

// To memory, then saved to disk, so the state outlives UTM; UTM's own "start" resumes a suspended VM.
const char* const UtmHost::kSuspend = R"(on run argv
tell application "UTM" to suspend virtual machine id (item 1 of argv) with saving
end run)";

const char* const UtmHost::kDelete = R"(on run argv
tell application "UTM"
set vm to virtual machine id (item 1 of argv)
if status of vm is paused then
stop vm by kill
else if status of vm is not stopped then
stop vm by force
end if
delete vm
end tell
end run)";

std::vector<std::string> UtmHost::scriptArgs(const char* script, const std::vector<std::string>& values)
{
    std::vector<std::string> list;

    for (const std::string& line : Text::split(script, '\n'))
    {
        list.insert(list.end(), { "-e", line });
    }

    list.insert(list.end(), values.begin(), values.end());
    return list;
}

std::pair<std::string, std::string> UtmHost::networkValues(const VmSettings::Network& n)
{
    const std::string& place = n.on("utm");

    return place.starts_with("bridged:") ? std::pair<std::string, std::string>{ "bridged", place.substr(8) }
                                         : std::pair<std::string, std::string>{ place, "" };
}

std::vector<std::string> UtmHost::createValues(const VmCreate& c)
{
    const fleet::VmEntry& entry = c.entry;
    const auto [mode, bridge] = networkValues(c.network);

    if (!entry.spec)
    {
        return
        {
            c.templateRef, entry.name, mode, bridge, entry.mac, c.bootDisk, c.sourceId,
            c.sourceHasBootDisk ? "yes" : "no"
        };
    }

    const fleet::VmSpec& spec = *entry.spec;
    return
    {
        entry.name, spec.arch == "arm64" ? "aarch64" : "x86_64", std::to_string(spec.memoryMib),
        std::to_string(spec.cpus), std::to_string(spec.diskGib * 1024), mode, bridge, entry.mac, c.bootDisk, spec.guest,
        c.disk
    };
}

// "<id> <mac>" on success; macOS's -1743 means the owner has not let the agent control UTM (Privacy & Security,
// Automation).
VmCreated UtmHost::created(const base::Process::Outcome& o, const std::string& what) const
{
    if (!o.ok())
    {
        const bool denied = Text::contains(o.errorOutput, "-1743") ||
                            Text::contains(o.errorOutput, "Not authorized to send Apple events");
        return
        {
            {},
            {},
            denied ? "automation" : "tool",
            denied ? "macOS has not allowed this agent to control UTM (System Settings, Privacy & Security, Automation)"
                   : failure(what, o)
        };
    }

    const std::vector<std::string> parts = Text::split(Text::trimmed(o.output), ' ');

    if (parts.size() != 2 || parts[0].empty())
    {
        return { {}, {}, "tool", what + ": UTM did not say which VM it made" };
    }

    return { parts[0], Text::lower(parts[1]), {}, {} };
}

VmCreated UtmHost::create(const VmCreate& c)
{
    const bool spec = bool(c.entry.spec);

    return created(
        (spec && c.disk.empty() ? m_exec : m_copy)(m_osascript, scriptArgs(spec ? kCreate : kClone, createValues(c))),
        spec ? "UTM make new virtual machine" : "UTM duplicate");
}

std::string UtmHost::simple(const char* script, const std::string& id, const std::string& what)
{
    const VmCreated vmCreated = created(m_exec(m_osascript, scriptArgs(script, { id })), what);

    if (vmCreated.code == "automation")
    {
        return vmCreated.error;
    }

    if (vmCreated.code == "tool" && !Text::contains(vmCreated.error, "did not say"))
    {
        return vmCreated.error;
    }

    return {};
}

VmPower UtmHost::power(const std::string& id)
{
    const auto result = m_exec(m_osascript, scriptArgs(kLook, { id }));
    const std::string state = result.ok() ? Text::split(Text::trimmed(result.output), ' ').front() : std::string();

    return state == "stopped"   ? VmPower::Stopped
           : state == "started" ? VmPower::Running
           : state == "paused"  ? VmPower::Suspended
                                : VmPower::Unknown;
}

// One line each: id, state, name. UTM is not started for it.
const char* const UtmHost::kList = R"(on run argv
if application "UTM" is not running then return ""
with timeout of 30 seconds
tell application "UTM"
set out to ""
repeat with vm in (get every virtual machine)
set state to "other"
if status of vm is stopped then set state to "stopped"
if status of vm is started then set state to "started"
if status of vm is paused then set state to "paused"
set out to out & (id of vm) & " " & state & " " & (name of vm) & linefeed
end repeat
return out
end tell
end timeout
end run)";

std::optional<std::vector<VmOther>> UtmHost::others(std::string* why)
{
    const auto result = m_exec(m_osascript, scriptArgs(kList, {}));

    if (!result.ok())
    {
        *why = created(result, "UTM list").error;

        return std::nullopt;
    }

    std::vector<VmOther> all;

    for (const std::string& line : Text::split(result.output, '\n'))
    {
        const std::size_t found = line.find(' ');
        const std::size_t b = found == std::string::npos ? found : line.find(' ', found + 1);

        if (b == std::string::npos)
        {
            continue;
        }

        const std::string state = line.substr(found + 1, b - found - 1);
        const VmPower power = state == "stopped"   ? VmPower::Stopped
                              : state == "started" ? VmPower::Running
                              : state == "paused"  ? VmPower::Suspended
                                                   : VmPower::Unknown;

        all.push_back({ line.substr(b + 1), {}, line.substr(0, found), power });
    }

    return all;
}

// Its files are in UTM's own container, which is in the user's home folder.
VmSource UtmHost::source(const std::string& id)
{
    const auto result = m_exec(m_osascript, scriptArgs(kLook, { id }));
    const auto parts = Text::split(result.ok() ? Text::trimmed(result.output) : std::string(), ' ');
    std::int64_t whole = 0;

    if (parts.size() != 2 || !Text::toInt64(parts[1], &whole))
    {
        return {};
    }

    constexpr std::int64_t mib = 1 << 20;

    constexpr std::int64_t most = std::int64_t(1) << 40;
    if (whole < 0 || whole > most)
    {
        return {};
    }

    return { -1, whole * mib, Fs::freeBytes(base::Platform::homeDir()) };
}

std::string UtmHost::start(const std::string& id)
{
    return simple(kStart, id, "UTM start");
}

std::string UtmHost::stop(const std::string& id)
{
    return simple(kStop, id, "UTM stop");
}

std::string UtmHost::shutDown(const std::string& id)
{
    return simple(kShutDown, id, "UTM stop (by request)");
}

std::string UtmHost::suspend(const std::string& id)
{
    return simple(kSuspend, id, "UTM suspend");
}

std::string UtmHost::resume(const std::string& id)
{
    return simple(kStart, id, "UTM start (resume)");
}

std::string UtmHost::remove(const std::string& id)
{
    return simple(kDelete, id, "UTM delete");
}

std::shared_ptr<VmHost> UtmHost::real(const VmSettings&, const std::function<bool()>&)
{
    return std::make_shared<UtmHost>(processExec(), "/usr/bin/osascript", processExec(kSnapshotTimeoutMs));
}

bool UtmHost::validNetwork(std::string_view network)
{
    static constexpr std::string_view kBridged = "bridged:";
    const std::string_view name = network.starts_with(kBridged) ? network.substr(kBridged.size()) : "";

    const auto isPlain = [](char c)
    {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    };

    return network == "shared" || network == "host" ||
           (!name.empty() && name.size() <= 15 && std::ranges::all_of(name, isPlain));
}

} // namespace updraft::vm_hosts
