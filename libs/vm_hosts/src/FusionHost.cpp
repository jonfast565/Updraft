#include "updraft/vm_hosts/FusionHost.h"

#include "GuestType.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/vm_hosts/VmCreate.h"
#include "updraft/vm_hosts/VmCreated.h"
#include "updraft/vm_hosts/VmHost.h"
#include "updraft/vm_hosts/VmOther.h"
#include "updraft/vm_hosts/VmPower.h"
#include "updraft/vm_hosts/VmSource.h"
#include "updraft/vm_hosts/VmSpace.h"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <memory>
#include <set>
#include <system_error>

namespace updraft::vm_hosts
{

using base::Fs;
using base::Text;

namespace
{

const char* const kBootImage = "updraft-boot.img";
const char* const kBootDescriptor = "updraft-boot.vmdk";
const GuestType kGuestTypes[] =
{
    {
        "debian",
        "arm-debian12-64",
        "debian12-64"
    },
    {
        "ubuntu",
        "arm-ubuntu-64",
        "ubuntu-64"
    },
    {
        "rhel",
        "arm-rhel9-64",
        "rhel9-64"
    },
    {
        "windows",
        "arm-windows11-64",
        "windows11-64"
    },
    {
        "other",
        "arm-other6xlinux-64",
        "other6xlinux-64"
    },
};

}

std::string FusionHost::guestType(const fleet::VmSpec& s)
{
    for (const GuestType& g : kGuestTypes)
    {
        if (s.guest == g.guest)
        {
            return s.arch == "arm64" ? g.arm64 : g.amd64;
        }
    }

    return s.arch == "arm64" ? "arm-other6xlinux-64" : "other6xlinux-64";
}

std::string FusionHost::vmxPath(const std::string& dir, const std::string& name)
{
    return Fs::utf8(Fs::path(dir) / (name + ".vmwarevm") / (name + ".vmx"));
}

std::vector<std::pair<std::string, std::string>> FusionHost::entries(const VmCreate& c, bool fromSpec)
{
    std::vector<std::pair<std::string, std::string>> e;
    const fleet::VmEntry& entry = c.entry;

    if (fromSpec)
    {
        e.insert(e.end(),
        {
            { "memsize", std::to_string(entry.spec->memoryMib) },
            { "numvcpus", std::to_string(entry.spec->cpus) },
            { "firmware", "efi" },
            { "nvme0.present", "TRUE" },
            { "nvme0:0.present", "TRUE" },
            { "nvme0:0.fileName", entry.name + ".vmdk" }
        });
    }

    // Windows on arm64 and the small kernels of cloud images have no e1000e driver; iPXE and wimboot are not signed for
    // Secure Boot
    const bool windows = fromSpec && entry.spec->guest == "windows";

    if (windows)
    {
        e.push_back({ "uefi.secureBoot.enabled", "FALSE" });
    }

    const std::string& net = c.network.on("fusion");
    const bool custom = net.starts_with("vmnet");

    e.push_back({ "ethernet0.present", "TRUE" });

    if (fromSpec)
    {
        e.push_back(
        {
            "ethernet0.virtualDev", windows || !c.disk.empty() ? "vmxnet3" : "e1000e"
        }); // a copy keeps the kind its system knows
    }

    e.push_back({ "ethernet0.connectionType", custom ? "custom" : net });

    if (custom)
    {
        e.push_back({ "ethernet0.vnet", net });
    }

    e.insert(e.end(), { { "ethernet0.addressType", "static" }, { "ethernet0.address", entry.mac } });

    if (!c.bootDisk.empty())
    {
        e.insert(
            e.end(),
            { { "sata0.present", "TRUE" }, { "sata0:0.present", "TRUE" }, { "sata0:0.fileName", kBootDescriptor } });
    }

    return e;
}

std::string FusionHost::flatDescriptor(const std::string& imageFile, std::int64_t bytes)
{
    const std::int64_t sectors = (bytes + 511) / 512;

    return "# Disk DescriptorFile\nversion=1\nCID=fffffffe\nparentCID=ffffffff\ncreateType=\"monolithicFlat\"\n\n"
           "RW " +
           std::to_string(sectors) + " FLAT \"" + imageFile +
           "\" 0\n\n"
           "ddb.adapterType = \"lsilogic\"\nddb.virtualHWVersion = \"21\"\n";
}

std::string FusionHost::vmxValue(const std::string& vmxText, std::string_view key)
{
    for (const std::string& line : Text::split(vmxText, '\n'))
    {
        const std::string trimmed = Text::trimmed(line);
        const std::size_t eq = trimmed.find('=');

        if (eq == std::string::npos || Text::trimmed(trimmed.substr(0, eq)) != key)
        {
            continue;
        }

        const std::size_t q1 = trimmed.find('"', eq);
        const std::size_t q2 = trimmed.rfind('"');
        if (q1 != std::string::npos && q2 > q1)
        {
            return trimmed.substr(q1 + 1, q2 - q1 - 1);
        }
    }

    return {};
}

std::string FusionHost::macFrom(const std::string& vmxText)
{
    return Text::lower(vmxValue(vmxText, "ethernet0.address"));
}

std::string FusionHost::set(const std::string& vmx, const std::string& key, const std::string& value)
{
    const auto result = m_exec(m_vmcli, { vmx, "ConfigParams", "SetEntry", key, value });

    return result.ok() ? std::string() : failure("vmcli ConfigParams SetEntry " + key, result);
}

// The raw image sits in the VM's folder behind a flat descriptor, so Fusion attaches it as a SATA disk.
std::string FusionHost::attachBootDisk(const std::string& vmx, const std::string& image)
{
    const auto dir = Fs::path(vmx).parent_path();
    std::error_code ec;

    std::filesystem::copy_file(Fs::path(image), dir / kBootImage, std::filesystem::copy_options::overwrite_existing,
                               ec);

    const auto size = std::filesystem::file_size(dir / kBootImage, ec);

    if (ec)
    {
        return "cannot copy the boot disk into the VM's folder: " + ec.message();
    }

    if (!Fs::writeFileAtomic(Fs::utf8(dir / kBootDescriptor), flatDescriptor(kBootImage, std::int64_t(size))))
    {
        return "cannot write the boot disk's descriptor";
    }

    return {};
}

// A whole copy: the original's snapshots stay with it, its boot entries come along, and Fusion gives the copy a
// hardware UUID of its own. What a clone that failed left in the new bundle goes: the bundle was not there before.
VmCreated FusionHost::cloned(const VmCreate& c, const std::string& vmx)
{
    const std::string from = c.sourceId.empty() ? c.templateRef : c.sourceId;
    const std::string bundle = Fs::utf8(Fs::path(vmx).parent_path());

    Fs::makeDirs(bundle);

    const auto copy = m_copy(m_vmrun, { "-T", "fusion", "clone", from, vmx, "full", "-cloneName=" + c.entry.name });
    if (!copy.ok())
    {
        (void)Fs::removeTree(bundle);
        return { {}, {}, "tool", withoutPaths(withoutPaths(failure("vmrun clone", copy), vmx), from) };
    }

    std::string why = c.sourceId.empty() ? std::string() : detachBootDisk(vmx);

    if (why.empty())
    {
        why = oneCard(vmx);
    }

    if (why.empty() && !c.entry.fromVm.empty())
    {
        why = set(vmx, "isolation.tools.hgfs.disable", "TRUE"); // the folders its owner shares with the original
    }

    return { vmx, {}, why.empty() ? "" : "tool", why };
}

// A copy is on the one network the command names, not on others the original has.
std::string FusionHost::oneCard(const std::string& vmx)
{
    const std::string text = Fs::readFile(vmx, 1 << 20).value_or("");

    if (vmxValue(text, "ethernet0.virtualDev").empty())
    {
        if (const std::string why = set(vmx, "ethernet0.virtualDev", "e1000e"); !why.empty())
        {
            return why;
        }
    }

    for (int n = 1; n < 10; ++n)
    {
        const std::string card = "ethernet" + std::to_string(n) + ".present";

        if (Text::lower(vmxValue(text, card)) != "true")
        {
            continue;
        }

        if (const std::string why = set(vmx, card, "FALSE"); !why.empty())
        {
            return why;
        }
    }

    return {};
}

// The original's iPXE boot disk, which Fusion copied under a name of its own ("updraft-boot-cl1.vmdk").
std::string FusionHost::detachBootDisk(const std::string& vmx)
{
    const std::string file = vmxValue(Fs::readFile(vmx, 1 << 20).value_or(""), "sata0:0.fileName");

    if (!file.starts_with("updraft-boot") || !file.ends_with(".vmdk") || file.find('/') != std::string::npos)
    {
        return {};
    }

    if (const std::string why = set(vmx, "sata0:0.present", "FALSE"); !why.empty())
    {
        return why;
    }

    if (const std::string why = set(vmx, "sata0:0.fileName", ""); !why.empty())
    {
        return why;
    }

    const auto folder = Fs::path(vmx).parent_path();
    std::error_code ec;

    std::filesystem::remove(folder / file, ec);
    std::filesystem::remove(folder / (file.substr(0, file.size() - 5) + "-flat.vmdk"), ec);
    return {};
}

std::int64_t FusionHost::capacityFrom(const std::string& start)
{
    std::int64_t sectors = 0;

    for (const std::string& line : Text::split(start, '\n'))
    {
        const auto parts = Text::split(line, ' ');
        std::int64_t n = 0;

        if (parts.size() < 3 || parts[0] != "RW" || !Text::toInt64(parts[1], &n))
        {
            continue;
        }

        if (n <= 0 || n > (std::int64_t(1) << 40) || (sectors += n) > (std::int64_t(1) << 40))
        {
            return -1;
        }
    }

    return sectors ? sectors * 512 : -1;
}

VmSource FusionHost::source(const std::string& vmx)
{
    VmSource source = VmHost::source(vmx);

    const auto folder = Fs::path(vmx).parent_path();
    for (const std::string& line : Text::split(Fs::readFile(vmx, 1 << 20).value_or(""), '\n'))
    {
        const std::string key = Text::trimmed(line.substr(0, line.find('=')));
        const std::string file = key.ends_with(".fileName") ? vmxValue(line, key) : std::string();

        if (!file.ends_with(".vmdk"))
        {
            continue;
        }

        source.diskBytes =
            std::max(source.diskBytes, capacityFrom(Fs::readPrefix(Fs::utf8(folder / file), 1 << 16).value_or("")));
    }

    return source;
}

std::set<std::string> FusionHost::vmxFilesIn(const std::filesystem::path& bundle)
{
    std::set<std::string> files;

    std::error_code ec;
    for (const auto& file : std::filesystem::directory_iterator(bundle, ec))
    {
        if (file.path().extension() == ".vmx")
        {
            files.insert(Fs::utf8(file.path()));
        }
    }

    return files;
}

// Fusion has no command for it: its own list of VMs, and the folder it makes them in.
std::optional<std::vector<VmOther>> FusionHost::others(std::string*)
{
    const auto home = Fs::path(m_home.empty() ? base::Platform::homeDir() : m_home);
    std::set<std::string> files;

    for (const std::string& line :
         Text::split(Fs::readFile(Fs::utf8(home / "Library/Application Support/VMware Fusion/vmInventory"), 1 << 22)
                         .value_or(""),
                     '\n'))
    {
        const std::string key = Text::trimmed(line.substr(0, line.find('=')));
        if (const std::string file = key.ends_with(".config") ? vmxValue(line, key) : std::string();
            file.ends_with(".vmx"))
        {
            files.insert(file);
        }
    }

    std::error_code ec;
    for (const auto& bundle : std::filesystem::directory_iterator(home / "Virtual Machines.localized", ec))
    {
        files.merge(vmxFilesIn(bundle.path()));
    }

    std::vector<VmOther> all;

    for (const std::string& file : files)
    {
        if (const auto text = Fs::readFile(file, 1 << 20))
        {
            const std::string name = vmxValue(*text, "displayName");

            all.push_back({ name.empty() ? Fs::utf8(Fs::path(file).stem()) : name, file, {}, VmPower::Unknown });
        }
    }

    return all;
}

VmCreated FusionHost::create(const VmCreate& wanted)
{
    const fleet::VmEntry& entry = wanted.entry;
    const std::string vmx = vmxPath(wanted.dir, entry.name);
    const std::string bundle = Fs::utf8(Fs::path(vmx).parent_path());

    if (Fs::existsAny(bundle))
    {
        return { {}, {}, "exists", vmx + " is already there" };
    }

    if (const VmCreated made = entry.spec ? madeNew(wanted, vmx, bundle) : cloned(wanted, vmx); !made.code.empty())
    {
        return made;
    }

    if (!wanted.bootDisk.empty())
    {
        if (const std::string why = attachBootDisk(vmx, wanted.bootDisk); !why.empty())
        {
            return { vmx, {}, "tool", why };
        }
    }

    for (const auto& [key, value] : entries(wanted, bool(entry.spec)))
    {
        if (const std::string why = set(vmx, key, value); !why.empty())
        {
            return { vmx, {}, "tool", why };
        }
    }

    return { vmx, macFrom(Fs::readFile(vmx, 1 << 20).value_or("")), {}, {} };
}

VmCreated FusionHost::madeNew(const VmCreate& wanted, const std::string& vmx, const std::string& bundle)
{
    const fleet::VmEntry& entry = wanted.entry;

    // vmcli writes NAME.vmx into the folder it is given, so it gets the bundle; a bundle it left half made is
    // removed (it was not there before: "exists" in create()).
    const auto created =
        m_exec(m_vmcli, { "VM", "Create", "-n", entry.name, "-d", bundle, "-c", guestType(*entry.spec) });
    std::error_code ec;

    if (!created.ok() || !Fs::existsAny(vmx))
    {
        std::filesystem::remove_all(Fs::path(bundle), ec);

        return
        {
            {},
            {},
            "tool",
            !created.ok() ? failure("vmcli VM Create", created) : "vmcli VM Create made no " + vmx
        };
    }

    const std::string disk = Fs::utf8(Fs::path(vmx).parent_path() / (entry.name + ".vmdk"));

    std::filesystem::remove(Fs::path(disk),
                            ec); // VM Create's own 20 GB disk, which the .vmx does not use: made to size below

    if (!wanted.disk.empty())
    {
        const std::string why = takeDisk(wanted.disk, disk);

        return why.empty() ? VmCreated{} : VmCreated{ vmx, {}, "tool", why };
    }

    const std::string size = std::to_string(entry.spec->diskGib) + "GB";
    const auto sized = m_exec(m_vmcli, { vmx, "Disk", "Create", "-f", disk, "-a", "lsilogic", "-s", size, "-t", "0" });

    return sized.ok() ? VmCreated{} : VmCreated{ vmx, {}, "tool", failure("vmcli Disk Create", sized) };
}

std::string FusionHost::start(const std::string& vmx)
{
    const auto result = m_exec(m_vmrun, { "-T", "fusion", "start", vmx, "nogui" });

    return result.ok() ? std::string() : failure("vmrun start", result);
}

std::string FusionHost::stop(const std::string& vmx)
{
    const auto result = m_exec(m_vmrun, { "-T", "fusion", "stop", vmx, "hard" });

    return result.ok() ? std::string() : withoutPaths(failure("vmrun stop", result), vmx);
}

// VMware Tools in the guest do it; without them vmrun says so.
std::string FusionHost::shutDown(const std::string& vmx)
{
    const auto result = m_exec(m_vmrun, { "-T", "fusion", "stop", vmx, "soft" });

    return result.ok() ? std::string() : withoutPaths(failure("vmrun stop", result), vmx);
}

std::string FusionHost::reset(const std::string& vmx)
{
    const auto result = m_exec(m_vmrun, { "-T", "fusion", "reset", vmx, "hard" });

    return result.ok() ? std::string() : withoutPaths(failure("vmrun reset", result), vmx);
}

// Suspended to disk ("hard": without asking VMware Tools in the guest first, so a guest without them suspends too).
std::string FusionHost::suspend(const std::string& vmx)
{
    const auto result = m_exec(m_vmrun, { "-T", "fusion", "suspend", vmx, "hard" });

    return result.ok() ? std::string() : failure("vmrun suspend", result);
}

// vmrun start resumes a suspended VM from its saved state (a VM that is powered off boots instead).
std::string FusionHost::resume(const std::string& vmx)
{
    const auto result = m_exec(m_vmrun, { "-T", "fusion", "start", vmx, "nogui" });

    return result.ok() ? std::string() : failure("vmrun start (resume)", result);
}

// Stopped first (an error there means it was not running); then Fusion deletes the VM and its files.
// deleteVM removes the files the .vmx names; the bundle was made by create for this VM alone, so what is left in it
// (logs, a half-made disk) goes with it.
std::string FusionHost::remove(const std::string& vmx)
{
    (void)m_exec(m_vmrun, { "-T", "fusion", "stop", vmx, "hard" });

    const auto result = m_exec(m_vmrun, { "-T", "fusion", "deleteVM", vmx });
    if (!result.ok())
    {
        return failure("vmrun deleteVM", result);
    }

    const std::filesystem::path bundle = Fs::path(vmx).parent_path();
    std::error_code ec;

    if (bundle.extension() == ".vmwarevm")
    {
        std::filesystem::remove_all(bundle, ec);
    }

    return ec ? "deleted, but the folder stays: " + ec.message() : std::string();
}

std::optional<std::vector<std::string>> FusionHost::countedLines(const std::string& output, std::string_view header)
{
    std::vector<std::string> lines = Text::split(output, '\n');

    if (lines.back().empty())
    {
        lines.pop_back(); // after the last line break
    }

    for (std::string& l : lines)
    {
        if (l.ends_with('\r'))
        {
            l.pop_back();
        }
    }

    const std::string start = std::string(header) + ": ";
    std::uint64_t count = 0;

    if (lines.empty() || !lines[0].starts_with(start) || !Text::toUInt64(lines[0].substr(start.size()), &count))
    {
        return std::nullopt;
    }

    if (count != lines.size() - 1)
    {
        return std::nullopt;
    }

    lines.erase(lines.begin());
    return lines;
}

// Running when vmrun lists it. Otherwise a .vmx that names a saved state is suspended; one that cannot be read, or a
// list that cannot be read whole, leaves it unknown. Only this VM's line is looked at, never kept or reported.
VmPower FusionHost::power(const std::string& vmx)
{
    const auto result = m_exec(m_vmrun, { "-T", "fusion", "list" });
    const auto running = result.ok() ? countedLines(result.output, "Total running VMs") : std::nullopt;

    if (!running)
    {
        return VmPower::Unknown;
    }

    for (const std::string& path : *running)
    {
        std::error_code ec;
        if (path == vmx || std::filesystem::equivalent(Fs::path(path), Fs::path(vmx), ec))
        {
            return VmPower::Running;
        }
    }

    const auto text = Fs::readFile(vmx, 1 << 20);

    if (!text)
    {
        return VmPower::Unknown;
    }

    return vmxValue(*text, "checkpoint.vmState").empty() ? VmPower::Stopped : VmPower::Suspended;
}

bool FusionHost::isSnapshotFile(const std::string& stem, const std::string& file)
{
    const std::string rest =
        file.starts_with(stem) ? file.substr(stem.size()) : file; // a VM may itself be called lab-000001

    if (rest.ends_with(".vmsn") || rest.ends_with(".vmem"))
    {
        return Text::contains(rest, "-Snapshot");
    }

    if (!rest.ends_with(".vmdk"))
    {
        return false;
    }

    for (std::size_t at = rest.find('-'); at != std::string::npos; at = rest.find('-', at + 1))
    {
        int n = 0;
        if (at + 7 < rest.size() && Text::fixedDigits(rest, at + 1, 6, &n) &&
            (rest[at + 7] == '.' || rest[at + 7] == '-'))
        {
            return true;
        }
    }

    return false;
}

std::optional<VmSpace> FusionHost::space(const std::string& vmx)
{
    const std::filesystem::path bundle = Fs::path(vmx).parent_path();
    const std::string stem = Fs::utf8(Fs::path(vmx).stem());
    VmSpace space;
    std::error_code ec;

    std::filesystem::directory_iterator it(bundle, ec);
    for (; !ec && it != std::filesystem::directory_iterator(); it.increment(ec))
    {
        std::error_code gone; // a lock file may go while this looks

        if (!it->is_regular_file(gone))
        {
            continue;
        }

        const std::int64_t bytes = std::int64_t(it->file_size(gone));

        if (gone)
        {
            continue;
        }

        const std::string name = Fs::utf8(it->path().filename());

        space.files[name] = bytes;

        if (!isSnapshotFile(stem, name))
        {
            continue;
        }

        space.snapshotBytes += bytes;

        if (name.ends_with(".vmdk"))
        {
            space.largestDelta = std::max(space.largestDelta, bytes);
        }
    }

    if (ec)
    {
        return std::nullopt;
    }

    std::int64_t mib = 0;
    if (Text::toInt64(vmxValue(Fs::readFile(vmx, 1 << 20).value_or(""), "memsize"), &mib) && mib > 0 && mib < (1 << 24))
    {
        space.memoryBytes = mib * 1024 * 1024;
    }

    space.freeBytes = Fs::freeBytes(Fs::utf8(bundle));
    return space;
}

// The tool's words go to the fleet server: without the VM's path in them.
std::string FusionHost::withoutPaths(std::string said, const std::string& vmx)
{
    said = Text::replaceAll(said, vmx, "the VM");
    return Text::replaceAll(said, Fs::utf8(Fs::path(vmx).parent_path()), "the VM's folder");
}

std::optional<std::vector<std::string>> FusionHost::snapshots(const std::string& vmx, std::string* why)
{
    const auto result = m_exec(m_vmrun, { "-T", "fusion", "listSnapshots", vmx });
    const auto names = result.ok() ? countedLines(result.output, "Total snapshots") : std::nullopt;

    if (!names && why)
    {
        *why = result.ok() ? "vmrun listSnapshots: its answer could not be read"
                           : withoutPaths(failure("vmrun listSnapshots", result), vmx);
    }

    return names;
}

std::string FusionHost::snapshotVerb(const std::string& verb, const std::string& vmx, const std::string& name)
{
    const auto result = m_slow(m_vmrun, { "-T", "fusion", verb, vmx, name });

    return result.ok() ? std::string() : withoutPaths(failure("vmrun " + verb, result), vmx);
}

std::string FusionHost::picture(const std::string& vmx, const std::string& file)
{
    const auto result = m_exec(m_vmcli, { vmx, "MKS", "captureScreenshot", file });

    return result.ok() ? std::string() : withoutPaths(failure("vmcli MKS captureScreenshot", result), vmx);
}

std::string FusionHost::takeSnapshot(const std::string& vmx, const std::string& name)
{
    return snapshotVerb("snapshot", vmx, name);
}

std::string FusionHost::revertTo(const std::string& vmx, const std::string& name)
{
    return snapshotVerb("revertToSnapshot", vmx, name);
}

// Never with andDeleteChildren: later snapshots become children of the one before this.
std::string FusionHost::deleteSnapshot(const std::string& vmx, const std::string& name)
{
    return snapshotVerb("deleteSnapshot", vmx, name);
}

std::shared_ptr<VmHost> FusionHost::real(const VmSettings& settings, const std::function<bool()>& leave)
{
    return std::make_shared<FusionHost>(settings.vmcli, settings.vmrun, processExec(),
                                        processExec(kSnapshotTimeoutMs, leave), processExec(kSnapshotTimeoutMs));
}

bool FusionHost::validNetwork(std::string_view network)
{
    const auto isDigit = [](char c)
    {
        return c >= '0' && c <= '9';
    };

    const bool vmnet = network.starts_with("vmnet") && network.size() > 5 && network.size() < 9 &&
                       std::all_of(network.begin() + 5, network.end(), isDigit);

    return vmnet || network == "nat" || network == "hostonly" || network == "bridged";
}

} // namespace updraft::vm_hosts
