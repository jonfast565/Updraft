#include "updraft/vm_hosts/QemuHost.h"

#include "updraft/base/Arch.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/vm_hosts/LibvirtHost.h"
#include "updraft/vm_hosts/VmFolder.h"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <memory>
#include <system_error>

namespace updraft::vm_hosts
{

using base::Fs;
using base::Json;
using base::Text;

namespace
{

const char* const kDisk = "disk.qcow2";
const char* const kBoot = "boot.img";
const char* const kVariables = "firmware.fd";
const char* const kVm = "vm.json";
const char* const kSocket = "qmp"; // short: the system limits the length of its path
const char* const kLog = "qemu.log";
const char* const kNotOurs = "the VM's folder is not the one this agent made";

constexpr int kPollMs = 500;
constexpr int kStartPolls = 30; // 15 s for QEMU to open its socket and run the VM
constexpr int kSteadyPolls = 4; // and 2 s in which it must not give up again
constexpr int kStopPolls = 60;  // 30 s to write the disk's last blocks

} // namespace

std::string QemuHost::write(const Vm& vm)
{
    return Json()
               .set("uuid", vm.uuid)
               .set("mac", vm.mac)
               .set("arch", vm.arch)
               .set("guest", vm.guest)
               .set("cpus", vm.cpus)
               .set("memory_mib", vm.memoryMib)
               .set("disk_gib", vm.diskGib)
               .set("boot_disk", vm.bootDisk)
               .dump(2) +
           "\n";
}

std::optional<QemuHost::Vm> QemuHost::read(const std::string& json)
{
    const auto parsed = Json::parse(json);

    if (!parsed || !parsed->isObject())
    {
        return std::nullopt;
    }

    const auto number = [&](const char* key, std::int64_t most)
    {
        const auto n = (*parsed)[key].integer();

        return n && *n > 0 && *n <= most ? int(*n) : 0;
    };

    Vm vm
    {
        (*parsed)["uuid"].asString(),
        (*parsed)["mac"].asString(),
        (*parsed)["arch"].asString(),
        (*parsed)["guest"].asString(),
        number("cpus", 1024),
        number("memory_mib", 1 << 24),
        number("disk_gib", 1 << 20),
        (*parsed)["boot_disk"].asBool(false)
    };

    const auto matches = [](char c)
    {
        return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || c == '-';
    };

    const bool plain = std::ranges::all_of(vm.uuid, matches);
    const auto& archs = fleet::Vms::archs();
    if (vm.uuid.size() != 36 || !plain || !fleet::Vms::validMac("qemu", vm.mac) ||
        std::ranges::find(archs, vm.arch) == archs.end())
    {
        return std::nullopt;
    }

    return vm.cpus && vm.memoryMib && vm.diskGib ? std::optional(vm) : std::nullopt;
}

std::string QemuHost::option(const std::string& value)
{
    return Text::replaceAll(value, ",", ",,");
}

// No sound, no window and no port: the screen is only for pictures. The boot disk is read-only: an installer cannot
// take it for its target.
std::vector<std::string> QemuHost::runArgs(const Vm& vm, const std::string& name, const std::string& folder,
                                           const std::string& firmware, bool accelerated)
{
    const bool arm = vm.arch == "arm64";
    const bool windows = vm.guest == "windows";

    const auto file = [&](const char* f)
    {
        return option(VmFolder::file(folder, f));
    };

    std::vector<std::string> list
    {
        "-nodefaults", "-no-user-config", "-name", name, "-uuid", vm.uuid, "-machine", arm ? "virt" : "q35", "-accel",
        accelerated ? "hvf" : "tcg", "-cpu", accelerated ? "host" : "max", "-smp", std::to_string(vm.cpus), "-m",
        std::to_string(vm.memoryMib), "-drive", "if=pflash,format=raw,readonly=on,file=" + option(firmware)
    };

    if (Fs::existsAny(VmFolder::file(folder, kVariables)))
    {
        list.insert(list.end(), { "-drive", std::string("if=pflash,format=raw,file=") + file(kVariables) });
    }

    // Windows has no virtio driver of its own
    list.insert(list.end(),
                {
                    "-drive", "if=none,id=disk,format=qcow2,discard=unmap,file=" + file(kDisk), "-device",
                    windows ? "nvme,serial=disk,drive=disk,bootindex=1" : "virtio-blk-pci,drive=disk,bootindex=1"
                });

    if (vm.bootDisk)
    {
        list.insert(list.end(),
                    {
                        "-drive", "if=none,id=boot,format=raw,readonly=on,file=" + file(kBoot), "-device",
                        windows ? "nvme,serial=boot,drive=boot,bootindex=2" : "virtio-blk-pci,drive=boot,bootindex=2"
                    });
    }

    list.insert(list.end(),
                {
                    "-netdev", "user,id=net", "-device",
                    std::string(windows ? "e1000e" : "virtio-net-pci") + ",netdev=net,romfile=,mac=" + vm.mac,
                    "-device", "virtio-rng-pci", "-device", "ramfb", "-device", "qemu-xhci", "-device", "usb-kbd",
                    "-device", "usb-tablet", "-serial", "null", "-monitor", "none", "-display", "none", "-qmp",
                    "unix:" + file(kSocket) + ",server=on,wait=off"
                });
    return list;
}

std::string QemuHost::defaultFolder()
{
    return base::Platform::currentArch() == base::Arch::Arm64 ? "/opt/homebrew/bin" : "/usr/local/bin";
}

QemuHost::Launch QemuHost::processLaunch()
{
    return [](const std::string& program, const std::vector<std::string>& args, const std::string& log)
    {
        std::string why;

        return base::Process::startDetached(program, args, {}, base::Environment::system(), log, &why) ? std::string()
                                                                                                       : why;
    };
}

std::string QemuHost::program(const std::string& arch) const
{
    return VmFolder::file(m_bin, arch == "arm64" ? "qemu-system-aarch64" : "qemu-system-x86_64");
}

std::string QemuHost::firmware(const std::string& arch, bool variables) const
{
    static const std::vector<std::string> armVars{ "edk2-aarch64-vars.fd", "edk2-arm-vars.fd" };
    static const std::vector<std::string> intelVars{ "edk2-x86_64-vars.fd", "edk2-i386-vars.fd" };
    static const std::vector<std::string> armCode{ "edk2-aarch64-code.fd" };
    static const std::vector<std::string> intelCode{ "edk2-x86_64-code.fd" };
    const bool arm = arch == "arm64";
    const auto folder = (Fs::path(m_bin).parent_path() / "share" / "qemu").lexically_normal();
    for (const std::string& name : variables ? (arm ? armVars : intelVars) : (arm ? armCode : intelCode))
    {
        if (const std::string file = Fs::utf8(folder / name); Fs::existsAny(file))
        {
            return file;
        }
    }

    return {};
}

std::string QemuHost::missing(const std::string& arch) const
{
    if (!Fs::existsAny(program(arch)))
    {
        return "QEMU for " + arch + " is not installed (brew install qemu)";
    }

    return firmware(arch, false).empty() ? "QEMU's UEFI firmware for " + arch + " is missing" : std::string();
}

// The id is "<uuid>:<folder>".
std::string QemuHost::ownedFolder(const std::string& id)
{
    const std::size_t colon = id.find(':');

    if (colon == std::string::npos)
    {
        return {};
    }

    const std::string folder = id.substr(colon + 1);

    return VmFolder::owns(folder, id.substr(0, colon)) ? folder : std::string();
}

std::optional<QemuHost::Vm> QemuHost::at(const std::string& folder)
{
    return read(Fs::readFile(VmFolder::file(folder, kVm), 1 << 16).value_or(""));
}

// QEMU's words go to the fleet server: without the owner's folders in them.
std::string QemuHost::withoutPaths(const std::string& said, const std::string& folder)
{
    const std::string home = base::Platform::homeDir();
    const std::string out = Text::replaceAll(said, folder, "the VM's folder");

    return home.size() > 1 ? Text::replaceAll(out, home, "~") : out;
}

VmCreated QemuHost::create(const VmCreate& c)
{
    const std::string folder = VmFolder::path(c.dir, c.entry.name);
    const std::string uuid = LibvirtHost::newUuid();

    if (Fs::existsAny(folder))
    {
        return { {}, {}, "exists", "there is already a folder for a VM " + c.entry.name };
    }

    if (!QmpClient::fits(VmFolder::file(folder, kSocket)))
    {
        return
        {
            {},
            {},
            "tool",
            "the folder for VMs has too long a path for QEMU's control socket: set vms.dir to a shorter one"
        };
    }

    Vm vm;
    std::error_code ec;
    std::string why =
        Fs::makeDirs(folder) && VmFolder::mark(folder, uuid) ? "" : "cannot write into the folder for VMs";

    // The disk, the seed and the control socket are this user's alone.
    if (why.empty())
    {
        std::filesystem::permissions(Fs::path(folder), std::filesystem::perms::owner_all, ec);
    }

    if (ec)
    {
        why = "cannot close the VM's folder to others: " + ec.message();
    }

    if (why.empty())
    {
        why = c.entry.spec ? fill(c, folder, &vm) : fillFromOriginal(c, folder, &vm);
    }

    vm.uuid = uuid;
    vm.mac = c.entry.mac;
    vm.bootDisk = !c.bootDisk.empty();

    if (why.empty() && vm.bootDisk)
    {
        std::filesystem::copy_file(Fs::path(c.bootDisk), Fs::path(folder) / kBoot, ec);
    }

    if (ec && why.empty())
    {
        why = "cannot copy the boot disk into the VM's folder: " + ec.message();
    }

    if (why.empty() && !Fs::writeFileAtomic(VmFolder::file(folder, kVm), write(vm)))
    {
        why = "cannot write the VM's description";
    }

    if (why.empty())
    {
        return { uuid + ":" + folder, vm.mac, {}, {} };
    }

    (void)VmFolder::remove(folder, uuid);
    return { {}, {}, "tool", withoutPaths(why, folder) };
}

std::string QemuHost::fill(const VmCreate& c, const std::string& folder, Vm* vm)
{
    const fleet::VmSpec& spec = *c.entry.spec;

    *vm =
    {
        {},
        {},
        spec.arch,
        spec.guest,
        spec.cpus,
        spec.memoryMib,
        spec.diskGib,
        false
    };

    if (const std::string why = missing(spec.arch); !why.empty())
    {
        return why;
    }

    const std::string disk = VmFolder::file(folder, kDisk);
    const std::string variables = firmware(spec.arch, true);
    std::error_code ec;

    if (!variables.empty())
    {
        std::filesystem::copy_file(Fs::path(variables), Fs::path(folder) / kVariables, ec);
    }

    if (!ec && !variables.empty())
    {
        std::filesystem::permissions(Fs::path(folder) / kVariables,
                                     std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, ec);
    }

    if (ec)
    {
        return "cannot copy the firmware's memory: " + ec.message();
    }

    if (!c.disk.empty())
    {
        return takeDisk(c.disk, disk);
    }

    const auto copy = m_copy(m_qemuImg, { "create", "-q", "-f", "qcow2", disk, std::to_string(spec.diskGib) + "G" });

    return copy.ok() ? std::string() : failure("qemu-img create", copy);
}

// The disk copied whole and the firmware's memory with it, which holds what an installed system starts from. A template
// is the folder of such a VM. The boot disk stays behind.
std::string QemuHost::fillFromOriginal(const VmCreate& c, const std::string& folder, Vm* vm)
{
    const std::string from = c.sourceId.empty() ? c.templateRef : ownedFolder(c.sourceId);
    const auto original = from.empty() ? std::nullopt : at(from);

    if (!original)
    {
        return "the original is not a QEMU VM that this agent made";
    }

    if (powerOf(from) != VmPower::Stopped)
    {
        return "the original must be off before it is copied";
    }

    *vm = *original;
    if (const std::string why = missing(vm->arch); !why.empty())
    {
        return why;
    }

    std::error_code ec;

    if (Fs::existsAny(VmFolder::file(from, kVariables)))
    {
        std::filesystem::copy_file(Fs::path(from) / kVariables, Fs::path(folder) / kVariables, ec);
    }

    if (ec)
    {
        return "cannot copy the firmware's memory: " + ec.message();
    }

    const auto copy = m_copy(m_qemuImg,
    {
        "convert", "-f", "qcow2", "-O", "qcow2", VmFolder::file(from, kDisk), VmFolder::file(folder, kDisk)
    });

    return copy.ok() ? std::string() : withoutPaths(failure("qemu-img convert", copy), from);
}

std::string QemuHost::start(const std::string& id)
{
    const std::string folder = ownedFolder(id);

    if (folder.empty())
    {
        return kNotOurs;
    }

    const VmPower now = powerOf(folder);

    if (now == VmPower::Running)
    {
        return {};
    }

    if (now == VmPower::Unknown)
    {
        return "QEMU did not say what the VM is doing, so it was not started again"; // two on one disk would ruin it
    }

    const auto vm = at(folder);

    if (!vm)
    {
        return "the VM's description could not be read";
    }

    if (const std::string why = missing(vm->arch); !why.empty())
    {
        return why;
    }

    const bool own = vm->arch == (base::Platform::currentArch() == base::Arch::Arm64 ? "arm64" : "amd64");
#ifdef __APPLE__
    const bool accelerated = own;
#else
    const bool accelerated = false;

    (void)own;
#endif

    const std::string name = Fs::utf8(Fs::path(folder).filename());
    if (const std::string why =
            m_launch(program(vm->arch), runArgs(*vm, name, folder, firmware(vm->arch, false), accelerated),
                     VmFolder::file(folder, kLog));
        !why.empty())
    {
        return withoutPaths("QEMU: " + why, folder);
    }

    return waitUntilRunning(folder);
}

std::string QemuHost::waitUntilRunning(const std::string& folder)
{
    int steady = 0;

    for (int polls = 0; polls < kStartPolls && steady < kSteadyPolls; ++polls)
    {
        m_pause(kPollMs);

        const bool running = powerOf(folder) == VmPower::Running;

        if (!running && steady > 0)
        {
            break;
        }

        steady += running ? 1 : 0;
    }

    if (steady >= kSteadyPolls)
    {
        return {};
    }

    const std::string said = Text::trimmed(Fs::readPrefix(VmFolder::file(folder, kLog), 1 << 16).value_or(""));
    const std::string last = said.substr(said.find_last_of('\n') + 1);

    return "QEMU: the VM did not stay running" +
           (last.empty() ? "" : " (" + Text::leftUtf16(withoutPaths(last, folder), 300) + ")");
}

// The power, as the other hypervisors' stop does; QEMU still writes out what the guest had handed to it.
std::string QemuHost::stop(const std::string& id)
{
    const std::string folder = ownedFolder(id);

    if (folder.empty())
    {
        return kNotOurs;
    }

    const auto said = m_ask(VmFolder::file(folder, kSocket), "quit", {});

    if (said.state == QmpClient::Answer::Gone)
    {
        return "the VM is not running";
    }

    if (!said.error.empty() && said.state == QmpClient::Answer::Said)
    {
        return "QEMU: " + withoutPaths(said.error, folder);
    }

    for (int polls = 0; polls < kStopPolls; ++polls)
    {
        if (powerOf(folder) == VmPower::Stopped)
        {
            return {};
        }

        m_pause(kPollMs);
    }

    return "QEMU did not end";
}

std::string QemuHost::shutDown(const std::string& id)
{
    return tell(id, "system_powerdown");
}

std::string QemuHost::reset(const std::string& id)
{
    return tell(id, "system_reset");
}

std::string QemuHost::tell(const std::string& id, const std::string& command)
{
    const std::string folder = ownedFolder(id);

    if (folder.empty())
    {
        return kNotOurs;
    }

    const auto said = m_ask(VmFolder::file(folder, kSocket), command, {});

    if (said.state == QmpClient::Answer::Gone)
    {
        return "the VM is not running";
    }

    return said.error.empty() ? std::string() : "QEMU: " + withoutPaths(said.error, folder);
}

std::string QemuHost::remove(const std::string& id)
{
    const std::string folder = ownedFolder(id);

    if (folder.empty())
    {
        return kNotOurs;
    }

    const VmPower now = powerOf(folder);

    if (now == VmPower::Unknown)
    {
        return "QEMU did not say what the VM is doing, so it was not deleted";
    }

    if (now == VmPower::Running)
    {
        if (const std::string why = stop(id); !why.empty())
        {
            return why;
        }
    }

    return VmFolder::remove(folder, id.substr(0, id.find(':')));
}

VmPower QemuHost::power(const std::string& id)
{
    const std::string folder = ownedFolder(id);

    return folder.empty() ? VmPower::Unknown : powerOf(folder);
}

// A VM that is off has no QEMU, so nobody has its socket open. A paused one still has its disk.
VmPower QemuHost::powerOf(const std::string& folder) const
{
    const auto said = m_ask(VmFolder::file(folder, kSocket), "query-status", {});

    if (said.state == QmpClient::Answer::Gone)
    {
        return VmPower::Stopped;
    }

    return said.state == QmpClient::Answer::Said ? VmPower::Running : VmPower::Unknown;
}

VmSource QemuHost::source(const std::string& id)
{
    const std::string folder = ownedFolder(id);
    const auto vm = folder.empty() ? std::nullopt : at(folder);

    if (!vm)
    {
        return {};
    }

    std::error_code ec;
    const auto takes = std::filesystem::file_size(Fs::path(folder) / kDisk, ec);

    return { std::int64_t(vm->diskGib) << 30, ec ? -1 : std::int64_t(takes), Fs::freeBytes(folder) };
}

std::string QemuHost::picture(const std::string& id, const std::string& file)
{
    const std::string folder = ownedFolder(id);

    if (folder.empty())
    {
        return kNotOurs;
    }

    const auto said =
        m_ask(VmFolder::file(folder, kSocket), "screendump", Json().set("filename", file).set("format", "png"));

    if (said.state == QmpClient::Answer::Gone)
    {
        return "the VM is not running";
    }

    return said.error.empty() ? std::string() : "QEMU: " + withoutPaths(said.error, folder);
}

std::shared_ptr<VmHost> QemuHost::real(const VmSettings& settings, const std::function<bool()>&)
{
    return std::make_shared<QemuHost>(settings.qemu, settings.qemuImg, processExec(kSnapshotTimeoutMs));
}

} // namespace updraft::vm_hosts
