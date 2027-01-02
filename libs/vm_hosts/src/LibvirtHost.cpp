#include "updraft/vm_hosts/LibvirtHost.h"

#include "updraft/vm_hosts/LibvirtXml.h"
#include "updraft/vm_hosts/VmFolder.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <functional>
#include <memory>
#include <pugixml.hpp>
#include <algorithm>
#include <filesystem>
#include <system_error>

namespace updraft::vm_hosts
{

using base::Fs;
using base::Text;

std::string LibvirtHost::newUuid()
{
    std::string raw = base::Crypto::randomBytes(16);
    raw[6] = char((raw[6] & 0x0f) | 0x40);
    raw[8] = char((raw[8] & 0x3f) | 0x80);
    std::string hex = base::Crypto::toHex(raw);

    for (const std::size_t at : { 20, 16, 12, 8 })
    {
        hex.insert(at, "-");
    }

    return hex;
}

bool LibvirtHost::validNetwork(std::string_view n)
{
    if (n == "user")
    {
        return true;
    }

    if (!n.starts_with("bridge:"))
    {
        return false;
    }

    n.remove_prefix(7);

    const auto matches = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' ||
               c == '.';
    };

    return !n.empty() && n.size() <= 15 && n.front() != '-' && n.front() != '.' && std::ranges::all_of(n, matches);
}

base::Process::Outcome LibvirtHost::virsh(std::vector<std::string> args)
{
    args.insert(args.begin(), { "-q", "-c", kUri });
    return m_exec(m_virsh, args);
}

// The template's disk copied whole, so the new VM does not hang on the template's file.
std::string LibvirtHost::cloneDisk(const VmCreate& c, const std::string& disk, std::string* templateXml)
{
    const std::string& original = c.sourceId.empty() ? c.templateRef : c.sourceId;
    const auto state = virsh({ "domstate", original });

    if (!state.ok())
    {
        return failure("virsh domstate", state);
    }

    if (Text::trimmed(state.output) != "shut off")
    {
        return "the original must be shut off before it is copied";
    }

    const auto xml = virsh({ "dumpxml", "--inactive", original });

    if (!xml.ok())
    {
        return failure("virsh dumpxml", xml);
    }

    *templateXml = xml.output;
    std::string why;
    const std::string from = LibvirtXml::disk(xml.output, &why);

    if (from.empty())
    {
        return "the original cannot be copied: " + why;
    }

    const auto result = m_slow(m_qemuImg, { "convert", "-O", "qcow2", from, disk });

    return result.ok() ? std::string() : failure("qemu-img convert", result);
}

// The boot entries an installed system left in the firmware's memory: without them Debian, for one, does not start. A
// VM that never ran has none yet, and libvirt makes them.
std::string LibvirtHost::copyVariables(const std::string& templateXml, const std::string& folder, std::string* xml)
{
    const auto stores = LibvirtXml::stores(templateXml);

    const auto disks = LibvirtXml::files(templateXml).size();
    if (stores.size() <= disks || !Fs::existsAny(stores.back().file))
    {
        return {};
    }

    const LibvirtXml::Store& from = stores.back();

    if (from.format != "raw" && from.format != "qcow2")
    {
        return {};
    }

    const std::string file = VmFolder::file(folder, "nvram.qcow2");

    const auto result = m_exec(m_qemuImg, { "convert", "-f", from.format, "-O", "qcow2", from.file, file });
    if (!result.ok())
    {
        return failure("qemu-img convert", result);
    }

    *xml = LibvirtXml::withOwnVariables(*xml, file);

    return {};
}

std::optional<std::vector<VmOther>> LibvirtHost::others(std::string* why)
{
    const auto result = virsh({ "list", "--all", "--name" });

    if (!result.ok())
    {
        *why = failure("virsh list", result);

        return std::nullopt;
    }

    std::vector<VmOther> all;

    for (const std::string& line : Text::split(result.output, '\n'))
    {
        if (const std::string name = Text::trimmed(line); !name.empty() && !name.starts_with("-"))
        {
            all.push_back({ name, name, {}, VmPower::Unknown });
        }
    }

    return all;
}

std::string LibvirtHost::makeDisks(const VmCreate& c, const std::string& folder, std::string* xml,
                                   const std::string& uuid)
{
    LibvirtXml::Vm vm
    {
        uuid,
        VmFolder::file(folder, "disk.qcow2"),
        {},
        false
    };

    if (!c.bootDisk.empty())
    {
        vm.bootDisk = VmFolder::file(folder, "boot.qcow2"); // a raw disk could not be in a snapshot

        const auto result = m_exec(m_qemuImg, { "convert", "-f", "raw", "-O", "qcow2", c.bootDisk, vm.bootDisk });
        if (!result.ok())
        {
            return failure("qemu-img convert", result);
        }
    }

    if (!c.entry.spec)
    {
        std::string original;
        std::string why = cloneDisk(c, vm.disk, &original);

        if (why.empty())
        {
            *xml = LibvirtXml::clone(original, c, vm, &why);
        }

        if (why.empty() && !xml->empty())
        {
            why = copyVariables(original, folder, xml);
        }

        return why.empty() && xml->empty() ? "the original cannot be copied" : why;
    }

    if (!c.disk.empty())
    {
        if (const std::string why = takeDisk(c.disk, vm.disk); !why.empty())
        {
            return why;
        }
    }
    else if (const auto result = m_exec(
                 m_qemuImg, { "create", "-q", "-f", "qcow2", vm.disk, std::to_string(c.entry.spec->diskGib) + "G" });
             !result.ok())
    {
        return failure("qemu-img create", result);
    }

    vm.kvm = virsh(
    {
        "domcapabilities", "--virttype", "kvm", "--arch", c.entry.spec->arch == "arm64" ? "aarch64" : "x86_64"
    })
                 .ok();

    *xml = LibvirtXml::domain(c, vm);

    return {};
}

VmCreated LibvirtHost::create(const VmCreate& c)
{
    const std::string& name = c.entry.name;
    const std::string folder = VmFolder::path(c.dir, name);
    const auto all = virsh({ "list", "--all", "--name" });

    if (!all.ok())
    {
        return { {}, {}, "tool", failure("virsh list", all) };
    }

    const auto names = Text::split(all.output, '\n');

    const auto matches = [&](const std::string& n)
    {
        return Text::trimmed(n) == name;
    };

    if (std::ranges::any_of(names, matches))
    {
        return { {}, {}, "exists", "libvirt already has a VM " + name };
    }

    if (Fs::existsAny(folder))
    {
        return { {}, {}, "exists", folder + " is already there" };
    }

    const std::string uuid = newUuid();
    const std::string description = VmFolder::file(folder, "domain.xml");
    std::string xml;
    std::string why;

    if (!Fs::makeDirs(folder) || !VmFolder::mark(folder, uuid))
    {
        why = "cannot write to " + folder;
    }

    if (why.empty())
    {
        why = makeDisks(c, folder, &xml, uuid);
    }

    if (why.empty() && !Fs::writeFileAtomic(description, xml))
    {
        why = "cannot write the VM's description";
    }

    if (why.empty())
    {
        const auto result = virsh({ "define", description });
        if (!result.ok())
        {
            why = failure("virsh define", result);
        }
    }

    if (!why.empty())
    {
        (void)VmFolder::remove(folder, uuid);
        return { {}, {}, "tool", why };
    }

    snapshotVariables(uuid, folder);

    const auto made = virsh({ "dumpxml", "--inactive", uuid });

    if (!made.ok())
    {
        return { uuid, {}, "tool", failure("virsh dumpxml", made) };
    }

    return { uuid, LibvirtXml::mac(made.output), {}, {} };
}

std::string LibvirtHost::simple(const std::string& verb, const std::string& uuid)
{
    const auto result = virsh({ verb, uuid });

    return result.ok() ? std::string() : failure("virsh " + verb, result);
}

std::string LibvirtHost::start(const std::string& uuid)
{
    return simple("start", uuid);
}

std::string LibvirtHost::stop(const std::string& uuid)
{
    return simple("destroy", uuid);
} // the power, not the VM

std::string LibvirtHost::shutDown(const std::string& uuid)
{
    return simple("shutdown", uuid);
}

std::string LibvirtHost::reset(const std::string& uuid)
{
    return simple("reset", uuid);
}

std::string LibvirtHost::suspend(const std::string& uuid)
{
    return simple("managedsave", uuid);
}

std::string LibvirtHost::resume(const std::string& uuid)
{
    return simple("start", uuid);
} // from the saved state, when there is one

std::string LibvirtHost::remove(const std::string& uuid)
{
    const auto xml = virsh({ "dumpxml", "--inactive", uuid });
    std::string folder;

    for (const std::string& file : xml.ok() ? LibvirtXml::files(xml.output) : std::vector<std::string>{})
    {
        if (const std::string its = Fs::utf8(Fs::path(file).parent_path()); VmFolder::owns(its, uuid))
        {
            folder = its;
        }
    }

    // undefine takes a running VM's description away and leaves it running on files that would then go
    const VmPower state = power(uuid);

    if (state == VmPower::Unknown)
    {
        return "cannot tell whether it is running; nothing was deleted";
    }

    if (const std::string why = state == VmPower::Running ? stop(uuid) : std::string(); !why.empty())
    {
        return why;
    }

    const auto result = virsh({ "undefine", uuid, "--managed-save", "--snapshots-metadata", "--nvram" });
    if (!result.ok())
    {
        return failure("virsh undefine", result);
    }

    return VmFolder::remove(folder, uuid);
}

// "shut off" is also what a VM with a saved state says; dominfo tells the two apart.
VmPower LibvirtHost::power(const std::string& uuid)
{
    const auto result = virsh({ "domstate", uuid });

    if (!result.ok())
    {
        return VmPower::Unknown;
    }

    const std::string state = Text::trimmed(result.output);

    if (state == "running" || state == "idle" || state == "paused" || state == "in shutdown" || state == "pmsuspended")
    {
        return VmPower::Running;
    }

    if (state == "crashed")
    {
        return VmPower::Stopped;
    }

    if (state != "shut off")
    {
        return VmPower::Unknown;
    }

    const auto info = virsh({ "dominfo", uuid });
    for (const std::string& line : Text::split(info.ok() ? info.output : std::string(), '\n'))
    {
        if (!line.starts_with("Managed save:"))
        {
            continue;
        }

        const std::string saved = Text::trimmed(line.substr(13));

        return saved == "yes" ? VmPower::Suspended : saved == "no" ? VmPower::Stopped : VmPower::Unknown;
    }

    return VmPower::Unknown;
}

} // namespace updraft::vm_hosts

// Snapshots and pictures of libvirt VMs. libvirt keeps a snapshot inside the VM's own qcow2 files: every disk and the
// UEFI boot variables, and the memory of a guest that runs. So all of them must be qcow2, which create() sees to.

namespace updraft::vm_hosts
{

using base::Json;

// libvirt picks the firmware when a VM is defined; its boot variables then get a qcow2 file of their own. A libvirt
// that does not take one keeps the VM as it was, without snapshots.
void LibvirtHost::snapshotVariables(const std::string& uuid, const std::string& folder)
{
    const auto made = virsh({ "dumpxml", "--inactive", uuid });
    const LibvirtXml::Variables from = LibvirtXml::variables(made.ok() ? made.output : std::string());

    if (from.file.empty() || (from.format != "raw" && from.format != "qcow2"))
    {
        return;
    }

    const std::string file = VmFolder::file(folder, "nvram.qcow2");

    if (Fs::existsAny(file))
    {
        return; // a copy brought its own
    }

    const std::string description = VmFolder::file(folder, "domain.xml");

    if (!m_exec(m_qemuImg, { "convert", "-f", from.format, "-O", "qcow2", from.file, file }).ok())
    {
        return;
    }

    const bool defined = Fs::writeFileAtomic(description, LibvirtXml::withVariables(made.output, file)) &&
                         virsh({ "define", description }).ok();
    const auto now = virsh({ "dumpxml", "--inactive", uuid });
    const auto stores = LibvirtXml::stores(now.ok() ? now.output : std::string());

    const auto matches = [&](const LibvirtXml::Store& s)
    {
        return s.file == file && s.format == "qcow2";
    };

    if (defined && std::ranges::any_of(stores, matches))
    {
        return;
    }

    if (Fs::writeFileAtomic(description, made.output))
    {
        (void)virsh({ "define", description });
    }

    Fs::remove(file);
}

std::optional<std::vector<std::string>> LibvirtHost::snapshots(const std::string& uuid, std::string* why)
{
    const auto result = virsh({ "snapshot-list", uuid, "--name" });

    if (!result.ok())
    {
        if (why)
        {
            *why = failure("virsh snapshot-list", result);
        }

        return std::nullopt;
    }

    std::vector<std::string> names;

    for (const std::string& line : Text::split(result.output, '\n'))
    {
        if (!Text::trimmed(line).empty())
        {
            names.push_back(Text::trimmed(line));
        }
    }

    return names;
}

// What qemu-img says of each file. Deleting a snapshot only marks clusters free, so it needs no room.
std::optional<VmSpace> LibvirtHost::space(const std::string& uuid)
{
    const auto xml = virsh({ "dumpxml", "--inactive", uuid });
    const auto stores = LibvirtXml::stores(xml.ok() ? xml.output : std::string());

    if (stores.empty())
    {
        return std::nullopt;
    }

    VmSpace out;
    out.memoryBytes = LibvirtXml::memoryBytes(xml.output);

    out.states.emplace();

    for (const LibvirtXml::Store& s : stores)
    {
        std::error_code ec;
        if (s.format != "qcow2" && !std::filesystem::exists(Fs::path(s.file), ec))
        {
            continue; // boot variables before the first start
        }

        const auto result = m_exec(m_qemuImg, { "info", "-U", "--output=json", s.file });
        const auto info = result.ok() ? Json::parse(result.output) : std::nullopt;

        if (!info || !(*info)["actual-size"].integer())
        {
            return std::nullopt;
        }

        out.files[s.file] = *(*info)["actual-size"].integer();

        for (const Json& snap : (*info)["snapshots"].array())
        {
            const std::int64_t state = std::max<std::int64_t>(0, snap["vm-state-size"].integer().value_or(0));
            std::int64_t& known = (*out.states)[snap["name"].asString()];
            known = std::max(known, state);

            out.snapshotBytes += state;
        }
    }

    std::error_code ec;
    const auto disk = std::filesystem::space(Fs::path(stores.front().file).parent_path(), ec);
    if (!ec)
    {
        out.freeBytes = std::int64_t(disk.available);
    }

    return out;
}

VmSource LibvirtHost::source(const std::string& uuid)
{
    VmSource source = VmHost::source(uuid);

    const auto xml = virsh({ "dumpxml", "--inactive", uuid });
    const std::string disk = LibvirtXml::disk(xml.ok() ? xml.output : std::string(), nullptr);
    const auto outcome =
        disk.empty() ? base::Process::Outcome{} : m_exec(m_qemuImg, { "info", "-U", "--output=json", disk });
    const auto info = outcome.ok() ? Json::parse(outcome.output) : std::nullopt;
    if (info)
    {
        source.diskBytes = (*info)["virtual-size"].integer().value_or(-1);
    }

    return source;
}

std::string LibvirtHost::takeSnapshot(const std::string& uuid, const std::string& name)
{
    const auto xml = virsh({ "dumpxml", "--inactive", uuid });
    const auto stores = LibvirtXml::stores(xml.ok() ? xml.output : std::string());

    if (stores.empty())
    {
        return "its disks could not be read";
    }

    const auto matches = [](const LibvirtXml::Store& s)
    {
        return s.format != "qcow2";
    };

    if (std::ranges::any_of(stores, matches))
    {
        return "a disk or its boot variables are not qcow2, so libvirt cannot snapshot it; make the VM anew";
    }

    // the saved memory is apart from the disks and would not be in the snapshot
    if (power(uuid) == VmPower::Suspended)
    {
        return "it is suspended: resume or stop it first";
    }

    const auto result = m_slow(m_virsh, { "-q", "-c", kUri, "snapshot-create-as", uuid, "--name", name, "--atomic" });

    return result.ok() ? std::string() : failure("virsh snapshot-create-as", result);
}

std::string LibvirtHost::revertTo(const std::string& uuid, const std::string& name)
{
    // memory saved by a suspend belongs to the disks as they are now: started on older ones it would ruin them
    if (power(uuid) == VmPower::Suspended)
    {
        if (const std::string why = simple("managedsave-remove", uuid); !why.empty())
        {
            return why;
        }
    }

    const auto result = m_slow(m_virsh, { "-q", "-c", kUri, "snapshot-revert", uuid, name });

    return result.ok() ? std::string() : failure("virsh snapshot-revert", result);
}

std::string LibvirtHost::deleteSnapshot(const std::string& uuid, const std::string& name)
{
    const auto result = m_slow(m_virsh, { "-q", "-c", kUri, "snapshot-delete", uuid, name });

    return result.ok() ? std::string() : failure("virsh snapshot-delete", result);
}

std::string LibvirtHost::picture(const std::string& uuid, const std::string& file)
{
    const auto result = virsh({ "screenshot", uuid, "--file", file });

    return result.ok() ? std::string() : failure("virsh screenshot", result);
}

std::shared_ptr<VmHost> LibvirtHost::real(const VmSettings& settings, const std::function<bool()>&)
{
    return std::make_shared<LibvirtHost>(settings.virsh, settings.qemuImg, processExec(5 * 60 * 1000, {}, true),
                                         processExec(kSnapshotTimeoutMs, {}, true));
}

} // namespace updraft::vm_hosts
