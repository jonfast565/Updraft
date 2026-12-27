#include "updraft/agent/VmHost.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <set>
#include <system_error>
#include <thread>

namespace updraft::agent
{

using base::Fs;
using base::Text;

namespace
{

const char* const kBootImage = "updraft-boot.img";
const char* const kBootDescriptor = "updraft-boot.vmdk";

// Fusion's guest types for vmcli -c, by guest and architecture.
struct GuestType
{
    const char *guest, *arm64, *amd64;
};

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

std::string lastLine(const std::string& text)
{
    const std::string t = Text::trimmed(text);
    const std::size_t nl = t.find_last_of('\n');
    return nl == std::string::npos ? t : t.substr(nl + 1);
}

} // namespace

std::int64_t VmSpace::total() const
{
    std::int64_t sum = 0;

    for (const auto& [name, bytes] : files)
    {
        sum += bytes;
    }

    return sum;
}

VmSource VmHost::source(const std::string& id)
{
    const auto files = space(id);
    return files ? VmSource{ -1, files->total(), files->freeBytes } : VmSource{};
}

void VmHost::sleep(int milliseconds)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

VmHost::Exec VmHost::processExec(int timeoutMs, std::function<bool()> leave, bool plainWords, Variables variables)
{
    if (plainWords)
    {
        variables.push_back({ "LC_ALL", "C" });
    }

    return [timeoutMs, leave = std::move(leave), variables = std::move(variables)](const std::string& program,
                                                                                   const std::vector<std::string>& args)
    {
        base::Process::Options o;
        o.timeoutMs = timeoutMs;
        o.mergeStderr = false;
        o.captureStderr = true;
        o.leave = leave;

        if (!variables.empty())
        {
            o.environment = base::Environment::system();
        }

        for (const auto& [name, value] : variables)
        {
            o.environment->insert(name, value);
        }

        o.stopAtExit = true; // vmrun start leaves the VM's process holding its pipes
        return base::Process::run(program, args, o);
    };
}

std::string VmHost::failure(const std::string& what, const base::Process::Outcome& o)
{
    if (!o.started)
    {
        return what + ": could not start (" + o.error + ")";
    }

    if (o.timedOut)
    {
        return what + ": timed out";
    }

    const std::string said = lastLine(o.errorOutput.empty() ? o.output : o.errorOutput);
    return what + ": exit " + std::to_string(o.exitCode) +
           (said.empty() ? "" : " (" + Text::leftUtf16(said, 300) + ")");
}

std::string VmHost::takeDisk(const std::string& from, const std::string& to)
{
    std::error_code ec;
    std::filesystem::rename(Fs::path(from), Fs::path(to), ec);
    return ec ? "cannot move the disk into the VM's folder: " + ec.message() : std::string();
}

// ---------------------------------------------------------------- Fusion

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
    const fleet::VmEntry& v = c.entry;

    if (fromSpec)
    {
        e.insert(e.end(),
        {
            { "memsize", std::to_string(v.spec->memoryMib) },
            { "numvcpus", std::to_string(v.spec->cpus) },
            { "firmware", "efi" },
            { "nvme0.present", "TRUE" },
            { "nvme0:0.present", "TRUE" },
            { "nvme0:0.fileName", v.name + ".vmdk" }
        });
    }

    // Windows on arm64 and the small kernels of cloud images have no e1000e driver; iPXE and wimboot are not signed for Secure Boot
    const bool windows = fromSpec && v.spec->guest == "windows";

    if (windows)
    {
        e.push_back({ "uefi.secureBoot.enabled", "FALSE" });
    }

    const std::string& net = c.network.fusion;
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

    e.insert(e.end(), { { "ethernet0.addressType", "static" }, { "ethernet0.address", v.mac } });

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
        const std::string t = Text::trimmed(line);
        const std::size_t eq = t.find('=');

        if (eq == std::string::npos || Text::trimmed(t.substr(0, eq)) != key)
        {
            continue;
        }

        const std::size_t q1 = t.find('"', eq), q2 = t.rfind('"');
        if (q1 != std::string::npos && q2 > q1)
        {
            return t.substr(q1 + 1, q2 - q1 - 1);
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
    const auto o = m_exec(m_vmcli, { vmx, "ConfigParams", "SetEntry", key, value });
    return o.ok() ? std::string() : failure("vmcli ConfigParams SetEntry " + key, o);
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

// A whole copy: the original's snapshots stay with it, its boot entries come along, and Fusion gives the copy a hardware
// UUID of its own. What a clone that failed left in the new bundle goes: the bundle was not there before.
VmCreated FusionHost::cloned(const VmCreate& c, const std::string& vmx)
{
    const std::string from = c.sourceId.empty() ? c.templateRef : c.sourceId,
                      bundle = Fs::utf8(Fs::path(vmx).parent_path());
    Fs::makeDirs(bundle);

    const auto o = m_copy(m_vmrun, { "-T", "fusion", "clone", from, vmx, "full", "-cloneName=" + c.entry.name });
    if (!o.ok())
    {
        (void)Fs::removeTree(bundle);
        return { {}, {}, "tool", withoutPaths(withoutPaths(failure("vmrun clone", o), vmx), from) };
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
    VmSource s = VmHost::source(vmx);

    const auto folder = Fs::path(vmx).parent_path();
    for (const std::string& line : Text::split(Fs::readFile(vmx, 1 << 20).value_or(""), '\n'))
    {
        const std::string key = Text::trimmed(line.substr(0, line.find('=')));
        const std::string file = key.ends_with(".fileName") ? vmxValue(line, key) : std::string();

        if (!file.ends_with(".vmdk"))
        {
            continue;
        }

        s.diskBytes =
            std::max(s.diskBytes, capacityFrom(Fs::readPrefix(Fs::utf8(folder / file), 1 << 16).value_or("")));
    }

    return s;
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

    std::error_code ec, inner;
    for (const auto& bundle : std::filesystem::directory_iterator(home / "Virtual Machines.localized", ec))
    {
        for (const auto& file : std::filesystem::directory_iterator(bundle.path(), inner))
        {
            if (file.path().extension() == ".vmx")
            {
                files.insert(Fs::utf8(file.path()));
            }
        }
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

VmCreated FusionHost::create(const VmCreate& c)
{
    const fleet::VmEntry& v = c.entry;
    const std::string vmx = vmxPath(c.dir, v.name), bundle = Fs::utf8(Fs::path(vmx).parent_path());

    if (Fs::existsAny(bundle))
    {
        return { {}, {}, "exists", vmx + " is already there" };
    }

    base::Process::Outcome o;
    if (v.spec)
    {
        // vmcli writes NAME.vmx into the folder it is given, so it gets the bundle; a bundle it left half made is
        // removed (it was not there before: "exists" above).
        o = m_exec(m_vmcli, { "VM", "Create", "-n", v.name, "-d", bundle, "-c", guestType(*v.spec) });

        if (!o.ok() || !Fs::existsAny(vmx))
        {
            std::error_code ec;
            std::filesystem::remove_all(Fs::path(bundle), ec);
            return { {}, {}, "tool", !o.ok() ? failure("vmcli VM Create", o) : "vmcli VM Create made no " + vmx };
        }

        const std::string disk = Fs::utf8(Fs::path(vmx).parent_path() / (v.name + ".vmdk"));
        std::error_code ec;
        std::filesystem::remove(Fs::path(disk),
                                ec); // VM Create's own 20 GB disk, which the .vmx does not use: made to size below

        if (!c.disk.empty())
        {
            if (const std::string why = takeDisk(c.disk, disk); !why.empty())
            {
                return { vmx, {}, "tool", why };
            }
        }
        else if (o = m_exec(m_vmcli,
        {
            vmx, "Disk", "Create", "-f", disk, "-a", "lsilogic", "-s", std::to_string(v.spec->diskGib) + "GB", "-t", "0"
        });
                 !o.ok())
        {
            return { vmx, {}, "tool", failure("vmcli Disk Create", o) };
        }
    }
    else if (const VmCreated copy = cloned(c, vmx); !copy.code.empty())
    {
        return copy;
    }

    if (!c.bootDisk.empty())
    {
        if (const std::string why = attachBootDisk(vmx, c.bootDisk); !why.empty())
        {
            return { vmx, {}, "tool", why };
        }
    }

    for (const auto& [key, value] : entries(c, bool(v.spec)))
    {
        if (const std::string why = set(vmx, key, value); !why.empty())
        {
            return { vmx, {}, "tool", why };
        }
    }

    return { vmx, macFrom(Fs::readFile(vmx, 1 << 20).value_or("")), {}, {} };
}

std::string FusionHost::start(const std::string& vmx)
{
    const auto o = m_exec(m_vmrun, { "-T", "fusion", "start", vmx, "nogui" });
    return o.ok() ? std::string() : failure("vmrun start", o);
}

std::string FusionHost::stop(const std::string& vmx)
{
    const auto o = m_exec(m_vmrun, { "-T", "fusion", "stop", vmx, "hard" });
    return o.ok() ? std::string() : withoutPaths(failure("vmrun stop", o), vmx);
}

// Suspended to disk ("hard": without asking VMware Tools in the guest first, so a guest without them suspends too).
std::string FusionHost::suspend(const std::string& vmx)
{
    const auto o = m_exec(m_vmrun, { "-T", "fusion", "suspend", vmx, "hard" });
    return o.ok() ? std::string() : failure("vmrun suspend", o);
}

// vmrun start resumes a suspended VM from its saved state (a VM that is powered off boots instead).
std::string FusionHost::resume(const std::string& vmx)
{
    const auto o = m_exec(m_vmrun, { "-T", "fusion", "start", vmx, "nogui" });
    return o.ok() ? std::string() : failure("vmrun start (resume)", o);
}

// Stopped first (an error there means it was not running); then Fusion deletes the VM and its files.
// deleteVM removes the files the .vmx names; the bundle was made by create for this VM alone, so what is left in it
// (logs, a half-made disk) goes with it.
std::string FusionHost::remove(const std::string& vmx)
{
    (void)m_exec(m_vmrun, { "-T", "fusion", "stop", vmx, "hard" });

    const auto o = m_exec(m_vmrun, { "-T", "fusion", "deleteVM", vmx });
    if (!o.ok())
    {
        return failure("vmrun deleteVM", o);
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
    const auto o = m_exec(m_vmrun, { "-T", "fusion", "list" });
    const auto running = o.ok() ? countedLines(o.output, "Total running VMs") : std::nullopt;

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
    VmSpace s;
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
        s.files[name] = bytes;

        if (!isSnapshotFile(stem, name))
        {
            continue;
        }

        s.snapshotBytes += bytes;

        if (name.ends_with(".vmdk"))
        {
            s.largestDelta = std::max(s.largestDelta, bytes);
        }
    }

    if (ec)
    {
        return std::nullopt;
    }

    std::int64_t mib = 0;
    if (Text::toInt64(vmxValue(Fs::readFile(vmx, 1 << 20).value_or(""), "memsize"), &mib) && mib > 0 && mib < (1 << 24))
    {
        s.memoryBytes = mib * 1024 * 1024;
    }

    s.freeBytes = Fs::freeBytes(Fs::utf8(bundle));
    return s;
}

// The tool's words go to the fleet server: without the VM's path in them.
std::string FusionHost::withoutPaths(std::string said, const std::string& vmx)
{
    said = Text::replaceAll(said, vmx, "the VM");
    return Text::replaceAll(said, Fs::utf8(Fs::path(vmx).parent_path()), "the VM's folder");
}

std::optional<std::vector<std::string>> FusionHost::snapshots(const std::string& vmx, std::string* why)
{
    const auto o = m_exec(m_vmrun, { "-T", "fusion", "listSnapshots", vmx });
    const auto names = o.ok() ? countedLines(o.output, "Total snapshots") : std::nullopt;

    if (!names && why)
    {
        *why = o.ok() ? "vmrun listSnapshots: its answer could not be read"
                      : withoutPaths(failure("vmrun listSnapshots", o), vmx);
    }

    return names;
}

std::string FusionHost::snapshotVerb(const std::string& verb, const std::string& vmx, const std::string& name)
{
    const auto o = m_slow(m_vmrun, { "-T", "fusion", verb, vmx, name });
    return o.ok() ? std::string() : withoutPaths(failure("vmrun " + verb, o), vmx);
}

std::string FusionHost::picture(const std::string& vmx, const std::string& file)
{
    const auto o = m_exec(m_vmcli, { vmx, "MKS", "captureScreenshot", file });
    return o.ok() ? std::string() : withoutPaths(failure("vmcli MKS captureScreenshot", o), vmx);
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

// ---------------------------------------------------------------- UTM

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
    std::vector<std::string> a;

    for (const std::string& line : Text::split(script, '\n'))
    {
        a.insert(a.end(), { "-e", line });
    }

    a.insert(a.end(), values.begin(), values.end());
    return a;
}

std::pair<std::string, std::string> UtmHost::networkValues(const AgentConfig::Vms::Network& n)
{
    if (n.utm.starts_with("bridged:"))
    {
        return { "bridged", n.utm.substr(8) };
    }

    return { n.utm, "" };
}

std::vector<std::string> UtmHost::createValues(const VmCreate& c)
{
    const fleet::VmEntry& v = c.entry;
    const auto [mode, bridge] = networkValues(c.network);

    if (!v.spec)
    {
        return
        {
            c.templateRef, v.name, mode, bridge, v.mac, c.bootDisk, c.sourceId, c.sourceHasBootDisk ? "yes" : "no"
        };
    }

    const fleet::VmSpec& s = *v.spec;
    return
    {
        v.name, s.arch == "arm64" ? "aarch64" : "x86_64", std::to_string(s.memoryMib), std::to_string(s.cpus),
        std::to_string(s.diskGib * 1024), mode, bridge, v.mac, c.bootDisk, s.guest, c.disk
    };
}

// "<id> <mac>" on success; macOS's -1743 means the owner has not let the agent control UTM (Privacy & Security, Automation).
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
    const VmCreated r = created(m_exec(m_osascript, scriptArgs(script, { id })), what);

    if (r.code == "automation")
    {
        return r.error;
    }

    if (r.code == "tool" && !Text::contains(r.error, "did not say"))
    {
        return r.error;
    }

    return {};
}

VmPower UtmHost::power(const std::string& id)
{
    const auto o = m_exec(m_osascript, scriptArgs(kLook, { id }));
    const std::string state = o.ok() ? Text::split(Text::trimmed(o.output), ' ').front() : std::string();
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
    const auto o = m_exec(m_osascript, scriptArgs(kList, {}));

    if (!o.ok())
    {
        *why = created(o, "UTM list").error;
        return std::nullopt;
    }

    std::vector<VmOther> all;

    for (const std::string& line : Text::split(o.output, '\n'))
    {
        const std::size_t a = line.find(' '), b = a == std::string::npos ? a : line.find(' ', a + 1);

        if (b == std::string::npos)
        {
            continue;
        }

        const std::string state = line.substr(a + 1, b - a - 1);
        const VmPower power = state == "stopped"   ? VmPower::Stopped
                              : state == "started" ? VmPower::Running
                              : state == "paused"  ? VmPower::Suspended
                                                   : VmPower::Unknown;
        all.push_back({ line.substr(b + 1), {}, line.substr(0, a), power });
    }

    return all;
}

// Its files are in UTM's own container, which is in the user's home folder.
VmSource UtmHost::source(const std::string& id)
{
    const auto o = m_exec(m_osascript, scriptArgs(kLook, { id }));
    const auto parts = Text::split(o.ok() ? Text::trimmed(o.output) : std::string(), ' ');
    std::int64_t whole = 0;

    if (parts.size() != 2 || !Text::toInt64(parts[1], &whole))
    {
        return {};
    }

    constexpr std::int64_t mib = 1 << 20, most = std::int64_t(1) << 40;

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

} // namespace updraft::agent
