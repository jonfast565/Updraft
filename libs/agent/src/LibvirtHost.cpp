#include "updraft/agent/LibvirtHost.h"

#include "updraft/agent/VmFolder.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <pugixml.hpp>

#include <algorithm>
#include <filesystem>
#include <system_error>

namespace updraft::agent
{

using base::Fs;
using base::Text;

namespace
{

// Builds and edits a <domain>.
class DomainWriter
{
public:
    static pugi::xml_node with(pugi::xml_node parent, const char* name,
                               const std::vector<std::pair<const char*, std::string>>& attributes = {},
                               const std::string& text = {})
    {
        pugi::xml_node n = parent.append_child(name);

        for (const auto& [key, value] : attributes)
        {
            n.append_attribute(key).set_value(value.c_str());
        }

        if (!text.empty())
        {
            n.text().set(text.c_str());
        }

        return n;
    }

    static void disk(pugi::xml_node devices, const std::string& file, const char* format, const char* target,
                     const char* bus, const char* order)
    {
        pugi::xml_node d = with(devices, "disk", { { "type", "file" }, { "device", "disk" } });
        with(d, "driver", { { "name", "qemu" }, { "type", format } });
        with(d, "source", { { "file", file } });
        with(d, "target", { { "dev", target }, { "bus", bus } });

        if (*order)
        {
            with(d, "boot", { { "order", order } });
        }
    }

    static void network(pugi::xml_node devices, const VmCreate& c, const char* model)
    {
        const std::string& net = c.network.libvirt;
        const bool bridge = net.starts_with("bridge:");
        pugi::xml_node i = with(devices, "interface", { { "type", bridge ? "bridge" : "user" } });
        with(i, "mac", { { "address", c.entry.mac } });

        if (bridge)
        {
            with(i, "source", { { "bridge", net.substr(7) } });
        }

        with(i, "model", { { "type", model } });
    }

    static std::string text(const pugi::xml_document& doc)
    {
        // our own pugixml is built without streams
        struct Writer : pugi::xml_writer
        {
            std::string out;

            void write(const void* data, size_t size) override { out.append(static_cast<const char*>(data), size); }
        } writer;

        doc.save(writer, "  ");
        return writer.out;
    }

    static bool isHardDisk(const pugi::xml_node& d)
    {
        const std::string device = d.attribute("device").as_string("disk");
        return device == "disk" || device == "lun";
    }
};

} // namespace

// ---------------------------------------------------------------- the XML

std::string LibvirtXml::domain(const VmCreate& c, const Vm& vm)
{
    using W = DomainWriter;
    const fleet::VmSpec& s = *c.entry.spec;
    const bool arm = s.arch == "arm64", windows = s.guest == "windows";
    pugi::xml_document doc;
    pugi::xml_node d = W::with(doc, "domain", { { "type", vm.kvm ? "kvm" : "qemu" } });
    W::with(d, "name", {}, c.entry.name);
    W::with(d, "uuid", {}, vm.uuid);
    W::with(d, "memory", { { "unit", "MiB" } }, std::to_string(s.memoryMib));
    W::with(d, "vcpu", {}, std::to_string(s.cpus));
    // iPXE and wimboot are not signed for Secure Boot
    pugi::xml_node os = W::with(d, "os", { { "firmware", "efi" } });
    W::with(os, "type", { { "arch", arm ? "aarch64" : "x86_64" }, { "machine", arm ? "virt" : "q35" } }, "hvm");
    W::with(W::with(os, "firmware"), "feature", { { "enabled", "no" }, { "name", "secure-boot" } });
    pugi::xml_node features = W::with(d, "features");
    W::with(features, "acpi");

    if (!arm)
    {
        W::with(features, "apic");
    }

    W::with(d, "cpu", { { "mode", vm.kvm ? "host-passthrough" : "maximum" } });
    pugi::xml_node devices = W::with(d, "devices");
    // Windows has no virtio driver of its own
    const char* bus = windows ? "sata" : "virtio";
    W::disk(devices, vm.disk, "qcow2", windows ? "sda" : "vda", bus, "1");

    if (!vm.bootDisk.empty())
    {
        W::disk(devices, vm.bootDisk, "qcow2", windows ? "sdb" : "vdb", bus, "2");
    }

    W::network(devices, c, windows ? "e1000e" : "virtio");
    W::with(W::with(devices, "serial", { { "type", "pty" } }), "target", { { "port", "0" } });
    W::with(W::with(devices, "console", { { "type", "pty" } }), "target", { { "type", "serial" }, { "port", "0" } });
    W::with(W::with(devices, "channel", { { "type", "unix" } }), "target",
            { { "type", "virtio" }, { "name", "org.qemu.guest_agent.0" } });
    W::with(W::with(devices, "rng", { { "model", "virtio" } }), "backend", { { "model", "random" } }, "/dev/urandom");
    // Setup and pictures need a screen. A socket only this user can open: a VNC port has no password.
    W::with(W::with(devices, "graphics", { { "type", "vnc" } }), "listen", { { "type", "socket" } });
    W::with(W::with(devices, "video"), "model", { { "type", windows ? "vga" : "virtio" } });
    return W::text(doc);
}

std::string LibvirtXml::mac(const std::string& xml)
{
    pugi::xml_document doc;

    if (!doc.load_buffer(xml.data(), xml.size()))
    {
        return {};
    }

    return Text::lower(
        doc.child("domain").child("devices").child("interface").child("mac").attribute("address").as_string());
}

std::vector<std::string> LibvirtXml::files(const std::string& xml)
{
    pugi::xml_document doc;
    std::vector<std::string> out;

    if (!doc.load_buffer(xml.data(), xml.size()))
    {
        return out;
    }

    for (const pugi::xml_node& d : doc.child("domain").child("devices").children("disk"))
    {
        if (DomainWriter::isHardDisk(d))
        {
            out.push_back(d.child("source").attribute("file").as_string());
        }
    }

    return out;
}

bool LibvirtXml::isBootDisk(const std::string& file)
{
    const auto path = Fs::path(file);
    return Fs::utf8(path.filename()) == "boot.qcow2" && Fs::existsAny(Fs::utf8(path.parent_path() / VmFolder::kMark));
}

std::string LibvirtXml::disk(const std::string& xml, std::string* why)
{
    std::vector<std::string> all = files(xml);

    if (all.size() > 1)
    {
        std::erase_if(all, &LibvirtXml::isBootDisk);
    }

    if (all.size() == 1 && Fs::isAbsolute(all[0]))
    {
        return all[0];
    }

    if (why)
    {
        *why = all.size() > 1 ? "it has more than one hard disk" : "it has no hard disk in a file";
    }

    return {};
}

std::string LibvirtXml::withVariables(const std::string& xml, const std::string& file)
{
    pugi::xml_document doc;

    if (!doc.load_buffer(xml.data(), xml.size()))
    {
        return {};
    }

    pugi::xml_node vars = doc.child("domain").child("os").child("nvram");

    if (!vars)
    {
        return {};
    }

    if (!vars.attribute("format"))
    {
        vars.append_attribute("format");
    }

    vars.attribute("format").set_value("qcow2");
    vars.text().set(file.c_str());
    return DomainWriter::text(doc);
}

std::string LibvirtXml::withOwnVariables(const std::string& xml, const std::string& file)
{
    pugi::xml_document doc;

    if (!doc.load_buffer(xml.data(), xml.size()))
    {
        return {};
    }

    DomainWriter::with(doc.child("domain").child("os"), "nvram", { { "format", "qcow2" } }, file);
    return DomainWriter::text(doc);
}

std::string LibvirtXml::clone(const std::string& templateXml, const VmCreate& c, const Vm& vm, std::string* why)
{
    using W = DomainWriter;

    if (disk(templateXml, why).empty())
    {
        return {};
    }

    pugi::xml_document doc;

    if (!doc.load_buffer(templateXml.data(), templateXml.size()))
    {
        return {};
    }

    pugi::xml_node d = doc.child("domain"), devices = d.child("devices");

    for (const char* own : { "name", "uuid", "title", "description" })
    {
        d.remove_child(own);
    }

    W::with(d, "name", {}, c.entry.name);
    W::with(d, "uuid", {}, vm.uuid);
    d.child("os").remove_child("nvram"); // the template's own boot variables: libvirt makes new ones
    std::string target = "vda", bus = "virtio";
    const std::string card =
        devices.child("interface").child("model").attribute("type").as_string("virtio"); // the kind its system knows

    for (pugi::xml_node n = devices.first_child(), next; n; n = next)
    {
        next = n.next_sibling();
        const std::string kind = n.name();

        if (kind == "interface" || (kind == "disk" && !W::isHardDisk(n)))
        {
            devices.remove_child(n);
            continue;
        }

        if (kind == "channel" && std::string(n.attribute("type").as_string()) == "unix")
        {
            n.remove_child("source"); // the template's own socket
        }

        if (kind != "disk")
        {
            continue;
        }

        if (isBootDisk(n.child("source").attribute("file").as_string()))
        {
            devices.remove_child(n);
            continue;
        }

        target = n.child("target").attribute("dev").as_string("vda");
        bus = n.child("target").attribute("bus").as_string("virtio");
        devices.remove_child(n);
    }

    // each device its own order: the older <os><boot/></os> cannot be mixed with that
    while (d.child("os").remove_child("boot"))
    {
    }

    W::disk(devices, vm.disk, "qcow2", target.c_str(), bus.c_str(), "1");

    if (!vm.bootDisk.empty())
    {
        W::disk(devices, vm.bootDisk, "qcow2", (target.substr(0, 2) + "z").c_str(), bus.c_str(), "2");
    }

    W::network(devices, c, card.c_str());
    return W::text(doc);
}

// ---------------------------------------------------------------- the host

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
    return !n.empty() && n.size() <= 15 && n.front() != '-' && n.front() != '.' &&
           std::all_of(n.begin(), n.end(),
                       [](char c)
                       {
                           return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                                  c == '-' || c == '_' || c == '.';
                       });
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

    const auto o = m_slow(m_qemuImg, { "convert", "-O", "qcow2", from, disk });
    return o.ok() ? std::string() : failure("qemu-img convert", o);
}

// The boot entries an installed system left in the firmware's memory: without them Debian, for one, does not start. A VM
// that never ran has none yet, and libvirt makes them.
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

    const auto o = m_exec(m_qemuImg, { "convert", "-f", from.format, "-O", "qcow2", from.file, file });
    if (!o.ok())
    {
        return failure("qemu-img convert", o);
    }

    *xml = LibvirtXml::withOwnVariables(*xml, file);
    return {};
}

std::optional<std::vector<VmOther>> LibvirtHost::others(std::string* why)
{
    const auto o = virsh({ "list", "--all", "--name" });

    if (!o.ok())
    {
        *why = failure("virsh list", o);
        return std::nullopt;
    }

    std::vector<VmOther> all;

    for (const std::string& line : Text::split(o.output, '\n'))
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

        const auto o = m_exec(m_qemuImg, { "convert", "-f", "raw", "-O", "qcow2", c.bootDisk, vm.bootDisk });
        if (!o.ok())
        {
            return failure("qemu-img convert", o);
        }
    }

    if (!c.entry.spec)
    {
        std::string original, why = cloneDisk(c, vm.disk, &original);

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
    else if (const auto o = m_exec(
                 m_qemuImg, { "create", "-q", "-f", "qcow2", vm.disk, std::to_string(c.entry.spec->diskGib) + "G" });
             !o.ok())
    {
        return failure("qemu-img create", o);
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
    const std::string &name = c.entry.name, folder = VmFolder::path(c.dir, name);
    const auto all = virsh({ "list", "--all", "--name" });

    if (!all.ok())
    {
        return { {}, {}, "tool", failure("virsh list", all) };
    }

    const auto names = Text::split(all.output, '\n');
    if (std::any_of(names.begin(), names.end(),
                    [&](const std::string& n)
                    {
                        return Text::trimmed(n) == name;
                    }))
    {
        return { {}, {}, "exists", "libvirt already has a VM " + name };
    }

    if (Fs::existsAny(folder))
    {
        return { {}, {}, "exists", folder + " is already there" };
    }

    const std::string uuid = newUuid(), description = VmFolder::file(folder, "domain.xml");
    std::string xml, why;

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
        const auto o = virsh({ "define", description });
        if (!o.ok())
        {
            why = failure("virsh define", o);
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
    const auto o = virsh({ verb, uuid });
    return o.ok() ? std::string() : failure("virsh " + verb, o);
}

std::string LibvirtHost::start(const std::string& uuid)
{
    return simple("start", uuid);
}

std::string LibvirtHost::stop(const std::string& uuid)
{
    return simple("destroy", uuid);
} // the power, not the VM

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

    const auto o = virsh({ "undefine", uuid, "--managed-save", "--snapshots-metadata", "--nvram" });
    if (!o.ok())
    {
        return failure("virsh undefine", o);
    }

    return VmFolder::remove(folder, uuid);
}

// "shut off" is also what a VM with a saved state says; dominfo tells the two apart.
VmPower LibvirtHost::power(const std::string& uuid)
{
    const auto o = virsh({ "domstate", uuid });

    if (!o.ok())
    {
        return VmPower::Unknown;
    }

    const std::string state = Text::trimmed(o.output);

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

} // namespace updraft::agent
