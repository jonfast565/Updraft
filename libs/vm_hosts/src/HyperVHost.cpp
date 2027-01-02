#include "updraft/vm_hosts/HyperVHost.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/vm_hosts/VmFolder.h"

#include <algorithm>
#include <functional>
#include <memory>

namespace updraft::vm_hosts
{

using base::Fs;
using base::Text;

// No double quotes in these: the whole script is one argument of powershell.exe -Command.
// The id is printed as soon as there is a VM, so one that is only half set up can still be deleted by the agent.
// Secure Boot off: iPXE and wimboot are not signed for it. The disk comes first, then the network.
const char* const HyperVHost::kCreate = R"($ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
if (Get-VM -ErrorAction Stop | Where-Object { $_.Name -eq $env:UPDRAFT_VM_NAME }) { 'exists'; exit 0 }
$cpus = [int]$env:UPDRAFT_VM_CPUS
$memory = [int64]$env:UPDRAFT_VM_MIB * 1MB
if ($env:UPDRAFT_VM_SOURCE) {
  $source = Get-VM -Id $env:UPDRAFT_VM_SOURCE
  if ($source.State -ne 'Off') { throw 'the original must be off' }
  $disks = @(Get-VMHardDiskDrive -VM $source)
  if ($source.Generation -ne 2) { throw 'the original is a generation 1 VM, which starts in another way' }
  if ($disks.Count -ne 1 -or $disks[0].Path -notlike '*.vhdx') { throw 'the original has checkpoints or other disks' }
  $cpus = $source.ProcessorCount
  $memory = $source.MemoryStartup
  Copy-Item -LiteralPath $disks[0].Path -Destination $env:UPDRAFT_VM_DISK
}
elseif ($env:UPDRAFT_VM_TEMPLATE) { Copy-Item -LiteralPath $env:UPDRAFT_VM_TEMPLATE -Destination $env:UPDRAFT_VM_DISK }
elseif ($env:UPDRAFT_VM_IMAGE) {
  $image = Get-VHD -Path $env:UPDRAFT_VM_IMAGE
  $size = [int64]$env:UPDRAFT_VM_GIB * 1GB
  if ($image.ParentPath -or $image.VhdType -eq 'Differencing') { throw 'the image refers to another file, which is not allowed' }
  if ($image.Size -gt $size) { throw 'the image holds a larger disk than was asked for' }
  Convert-VHD -Path $env:UPDRAFT_VM_IMAGE -DestinationPath $env:UPDRAFT_VM_DISK -VHDType Dynamic
  if ($image.Size -lt $size) { Resize-VHD -Path $env:UPDRAFT_VM_DISK -SizeBytes $size }
}
else { New-VHD -Path $env:UPDRAFT_VM_DISK -Dynamic -SizeBytes ([int64]$env:UPDRAFT_VM_GIB * 1GB) | Out-Null }
$vm = New-VM -Name $env:UPDRAFT_VM_NAME -Path $env:UPDRAFT_VM_FOLDER -Generation 2 -MemoryStartupBytes $memory -VHDPath $env:UPDRAFT_VM_DISK -SwitchName $env:UPDRAFT_VM_SWITCH
'id ' + $vm.Id
Set-VM -VM $vm -ProcessorCount $cpus -StaticMemory -AutomaticCheckpointsEnabled $false
$nic = Get-VMNetworkAdapter -VM $vm
Set-VMNetworkAdapter -VMNetworkAdapter $nic -StaticMacAddress ($env:UPDRAFT_VM_MAC -replace ':', '')
Set-VMFirmware -VM $vm -EnableSecureBoot Off -BootOrder (Get-VMHardDiskDrive -VM $vm), (Get-VMNetworkAdapter -VM $vm)
'mac ' + (Get-VMNetworkAdapter -VM $vm).MacAddress)";

const char* const HyperVHost::kStart = R"($ErrorActionPreference = 'Stop'
Start-VM -VM (Get-VM -Id $env:UPDRAFT_VM_ID))";

const char* const HyperVHost::kStop = R"($ErrorActionPreference = 'Stop'
Stop-VM -VM (Get-VM -Id $env:UPDRAFT_VM_ID) -TurnOff -Force)";

// Without -Force it would ask when somebody is signed in, and with it Windows closes what is open.
const char* const HyperVHost::kShutDown = R"($ErrorActionPreference = 'Stop'
Stop-VM -VM (Get-VM -Id $env:UPDRAFT_VM_ID) -Force)";

const char* const HyperVHost::kReset = R"($ErrorActionPreference = 'Stop'
Restart-VM -VM (Get-VM -Id $env:UPDRAFT_VM_ID) -Force)";

const char* const HyperVHost::kSuspend = R"($ErrorActionPreference = 'Stop'
Save-VM -VM (Get-VM -Id $env:UPDRAFT_VM_ID))";

const char* const HyperVHost::kDelete = R"($ErrorActionPreference = 'Stop'
$vm = Get-VM -Id $env:UPDRAFT_VM_ID
if ($vm.State -ne 'Off' -and $vm.State -ne 'Saved') { Stop-VM -VM $vm -TurnOff -Force }
'folder ' + $vm.Path
Remove-VM -VM $vm -Force)";

const char* const HyperVHost::kPower = R"($ErrorActionPreference = 'Stop'
'state ' + (Get-VM -Id $env:UPDRAFT_VM_ID).State)";

const char* const HyperVHost::kLook = R"($ErrorActionPreference = 'Stop'
$disks = @(Get-VMHardDiskDrive -VM (Get-VM -Id $env:UPDRAFT_VM_ID) | ForEach-Object { Get-VHD -Path $_.Path })
'disk ' + ($disks | Measure-Object -Property Size -Maximum).Maximum
'files ' + ($disks | Measure-Object -Property FileSize -Sum).Sum
'free ' + (New-Object System.IO.DriveInfo ([System.IO.Path]::GetPathRoot($disks[0].Path))).AvailableFreeSpace)";

const char* const HyperVHost::kList = R"($ErrorActionPreference = 'Stop'
Get-VM | ForEach-Object { 'vm ' + $_.Id + ' ' + $_.State + ' ' + $_.Name })";

// "<key> <rest>" from the script's own output lines.
std::string HyperVHost::said(const base::Process::Outcome& o, std::string_view key)
{
    for (const std::string& line : Text::split(o.output, '\n'))
    {
        if (line.starts_with(std::string(key) + " "))
        {
            return Text::trimmed(line.substr(key.size() + 1));
        }
    }

    return {};
}

// Hyper-V's cmdlets want Windows' own separators.
std::string HyperVHost::nativePath(const std::string& path)
{
#ifdef _WIN32
    return Text::replaceAll(path, "/", "\\");
#else
    return path;
#endif
}

// 00155D001234 -> 00:15:5d:00:12:34
std::string HyperVHost::withColons(const std::string& mac)
{
    if (mac.size() != 12)
    {
        return {};
    }

    std::string out = Text::lower(mac);

    for (const std::size_t at : { 10, 8, 6, 4, 2 })
    {
        out.insert(at, ":");
    }

    return out;
}

HyperVHost::Run HyperVHost::powerShell(const std::string& program)
{
    return [program](const std::string& script, const Values& values)
    {
        base::Process::Options options;
        options.timeoutMs = 30 * 60 * 1000; // a template's disk is copied whole
        options.mergeStderr = false;
        options.captureStderr = true;
        options.environment = base::Environment::system();

        for (const auto& [name, value] : values)
        {
            options.environment->insert(kPrefix + name, value);
        }

        return base::Process::run(program, { "-NoLogo", "-NoProfile", "-NonInteractive", "-Command", script }, options);
    };
}

bool HyperVHost::validSwitch(std::string_view name)
{
    const auto matches = [](char c)
    {
        return static_cast<unsigned char>(c) >= 0x20 && c != 0x7f &&
               std::string_view("*?[]`").find(c) == std::string_view::npos;
    };

    return !name.empty() && name.size() <= 64 && std::ranges::all_of(name, matches);
}

VmCreated HyperVHost::create(const VmCreate& c)
{
    const std::string& name = c.entry.name;
    const std::string folder = VmFolder::path(c.dir, name);

    if (Fs::existsAny(folder))
    {
        return { {}, {}, "exists", folder + " is already there" };
    }

    if (!Fs::makeDirs(folder))
    {
        return { {}, {}, "tool", "cannot write to " + folder };
    }

    const fleet::VmSpec spec = c.entry.spec.value_or(fleet::VmSpec{});
    const auto result = m_run(kCreate,
    {
        { "NAME", name },
        { "FOLDER", nativePath(folder) },
        { "DISK", nativePath(VmFolder::file(folder, "disk.vhdx")) },
        { "TEMPLATE", c.entry.spec ? std::string() : nativePath(c.templateRef) },
        { "SOURCE", c.sourceId },
        { "IMAGE", nativePath(c.image) },
        { "GIB", std::to_string(spec.diskGib) },
        { "MIB", std::to_string(spec.memoryMib) },
        { "CPUS", std::to_string(spec.cpus) },
        { "MAC", c.entry.mac },
        { "SWITCH", c.network.on("hyperv") }
    });
    const std::string id = said(result, "id");

    if (id.empty())
    {
        // no VM: the folder was made above, for it alone
        Fs::removeTree(folder);

        if (result.ok() && Text::trimmed(result.output) == "exists")
        {
            return { {}, {}, "exists", "Hyper-V already has a VM " + name };
        }

        return
        {
            {},
            {},
            "tool",
            result.ok() ? "Hyper-V did not say which VM it made" : failure("Hyper-V New-VM", result)
        };
    }

    const bool marked = VmFolder::mark(folder, id);

    if (!result.ok())
    {
        return { id, {}, "tool", failure("Hyper-V New-VM", result) };
    }

    if (!marked)
    {
        return { id, {}, "tool", "cannot mark " + folder + " as this VM's" };
    }

    return { id, withColons(said(result, "mac")), {}, {} };
}

std::string HyperVHost::simple(const char* script, const std::string& id, const std::string& what)
{
    const auto result = m_run(script, { { "ID", id } });

    return result.ok() ? std::string() : failure("Hyper-V " + what, result);
}

std::string HyperVHost::start(const std::string& id)
{
    return simple(kStart, id, "Start-VM");
}

std::string HyperVHost::stop(const std::string& id)
{
    return simple(kStop, id, "Stop-VM");
}

std::string HyperVHost::shutDown(const std::string& id)
{
    return simple(kShutDown, id, "Stop-VM (shut down)");
}

std::string HyperVHost::reset(const std::string& id)
{
    return simple(kReset, id, "Restart-VM");
}

std::string HyperVHost::suspend(const std::string& id)
{
    return simple(kSuspend, id, "Save-VM");
}

std::string HyperVHost::resume(const std::string& id)
{
    return simple(kStart, id, "Start-VM (resume)");
}

// Hyper-V names the folder it keeps the VM in, which is one below the agent's or the agent's own.
std::string HyperVHost::remove(const std::string& id)
{
    const auto result = m_run(kDelete, { { "ID", id } });

    if (!result.ok())
    {
        return failure("Hyper-V Remove-VM", result);
    }

    const std::string folder = said(result, "folder");
    const std::string above = folder.empty() ? folder : Fs::utf8(Fs::path(folder).parent_path());

    return VmFolder::remove(VmFolder::owns(folder, id) ? folder : above, id);
}

VmPower HyperVHost::power(const std::string& id)
{
    const auto result = m_run(kPower, { { "ID", id } });
    const std::string state = result.ok() ? said(result, "state") : std::string();

    if (state == "Off")
    {
        return VmPower::Stopped;
    }

    if (state == "Saved")
    {
        return VmPower::Suspended;
    }

    return state == "Running" || state == "Paused" ? VmPower::Running : VmPower::Unknown;
}

std::optional<std::vector<VmOther>> HyperVHost::others(std::string* why)
{
    const auto result = m_run(kList, {});

    if (!result.ok())
    {
        *why = failure("Hyper-V Get-VM", result);

        return std::nullopt;
    }

    std::vector<VmOther> all;

    for (const std::string& raw : Text::split(result.output, '\n'))
    {
        const std::string line = Text::trimmed(raw);
        const std::size_t found = line.find(' ', 3);
        const std::size_t b = found == std::string::npos ? found : line.find(' ', found + 1);

        if (!line.starts_with("vm ") || b == std::string::npos)
        {
            continue;
        }

        const std::string state = line.substr(found + 1, b - found - 1);
        const VmPower power = state == "Off"                            ? VmPower::Stopped
                              : state == "Saved"                        ? VmPower::Suspended
                              : state == "Running" || state == "Paused" ? VmPower::Running
                                                                        : VmPower::Unknown;

        all.push_back({ line.substr(b + 1), {}, line.substr(3, found - 3), power });
    }

    return all;
}

VmSource HyperVHost::source(const std::string& id)
{
    const auto result = m_run(kLook, { { "ID", id } });

    const auto bytes = [&](const char* key)
    {
        std::int64_t n = 0;

        return result.ok() && Text::toInt64(said(result, key), &n) && n > 0 ? n : -1;
    };

    return { bytes("disk"), bytes("files"), bytes("free") };
}

std::string HyperVHost::snapshotsUnsupported() const
{
    return "snapshots of Hyper-V VMs are not supported";
}

std::shared_ptr<VmHost> HyperVHost::real(const VmSettings& settings, const std::function<bool()>&)
{
    return std::make_shared<HyperVHost>(
        powerShell(settings.powershell.empty() ? base::Platform::powerShell() : settings.powershell));
}

// It reads its own format only, and no seed disk can be made for it.
std::string HyperVHost::imageRefusal(const VmSettings::Image& image) const
{
    if (image.file.empty() || image.format != "vhdx")
    {
        return "image";
    }

    return image.seed.empty() ? "" : "image-seed";
}

} // namespace updraft::vm_hosts
