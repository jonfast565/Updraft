#include "updraft/vm_hosts/LibvirtXml.h"

#include "DomainWriter.h"
#include "updraft/vm_hosts/VmFolder.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

#include <pugixml.hpp>

namespace updraft::vm_hosts
{

using base::Fs;
using base::Text;

std::string LibvirtXml::domain(const VmCreate& c, const Vm& vm)
{
    using W = DomainWriter;
    const fleet::VmSpec& spec = *c.entry.spec;
    const bool arm = spec.arch == "arm64";
    const bool windows = spec.guest == "windows";
    pugi::xml_document doc;
    pugi::xml_node node = W::with(doc, "domain", { { "type", vm.kvm ? "kvm" : "qemu" } });

    W::with(node, "name", {}, c.entry.name);
    W::with(node, "uuid", {}, vm.uuid);
    W::with(node, "memory", { { "unit", "MiB" } }, std::to_string(spec.memoryMib));
    W::with(node, "vcpu", {}, std::to_string(spec.cpus));

    // iPXE and wimboot are not signed for Secure Boot
    pugi::xml_node os = W::with(node, "os", { { "firmware", "efi" } });

    W::with(os, "type", { { "arch", arm ? "aarch64" : "x86_64" }, { "machine", arm ? "virt" : "q35" } }, "hvm");
    W::with(W::with(os, "firmware"), "feature", { { "enabled", "no" }, { "name", "secure-boot" } });

    pugi::xml_node features = W::with(node, "features");

    W::with(features, "acpi");

    if (!arm)
    {
        W::with(features, "apic");
    }

    W::with(node, "cpu", { { "mode", vm.kvm ? "host-passthrough" : "maximum" } });

    pugi::xml_node devices = W::with(node, "devices");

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

    pugi::xml_node node = doc.child("domain");
    pugi::xml_node devices = node.child("devices");

    for (const char* own : { "name", "uuid", "title", "description" })
    {
        node.remove_child(own);
    }

    W::with(node, "name", {}, c.entry.name);
    W::with(node, "uuid", {}, vm.uuid);
    node.child("os").remove_child("nvram"); // the template's own boot variables: libvirt makes new ones

    std::string target = "vda";
    std::string bus = "virtio";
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
    while (node.child("os").remove_child("boot"))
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

std::vector<LibvirtXml::Store> LibvirtXml::stores(const std::string& xml)
{
    std::vector<Store> out;
    pugi::xml_document doc;

    if (!doc.load_buffer(xml.data(), xml.size()))
    {
        return out;
    }

    const pugi::xml_node domain = doc.child("domain");

    for (const pugi::xml_node& d : domain.child("devices").children("disk"))
    {
        const std::string device = d.attribute("device").as_string("disk");
        if (device == "disk" || device == "lun")
        {
            out.push_back(
                { d.child("source").attribute("file").as_string(), d.child("driver").attribute("type").as_string() });
        }
    }

    if (const pugi::xml_node vars = domain.child("os").child("nvram"))
    {
        out.push_back({ vars.child_value(), vars.attribute("format").as_string("raw") });
    }

    return out;
}

LibvirtXml::Variables LibvirtXml::variables(const std::string& xml)
{
    pugi::xml_document doc;

    if (!doc.load_buffer(xml.data(), xml.size()))
    {
        return {};
    }

    const pugi::xml_node vars = doc.child("domain").child("os").child("nvram");

    return { vars.attribute("template").as_string(), vars.attribute("templateFormat").as_string("raw") };
}

std::int64_t LibvirtXml::memoryBytes(const std::string& xml)
{
    pugi::xml_document doc;

    if (!doc.load_buffer(xml.data(), xml.size()))
    {
        return 0;
    }

    const pugi::xml_node memory = doc.child("domain").child("memory");
    const std::string unit = memory.attribute("unit").as_string("KiB");

    return memory.text().as_llong() * (unit == "MiB"   ? 1024 * 1024
                                       : unit == "GiB" ? 1024 * 1024 * 1024
                                       : unit == "KiB" ? 1024
                                                       : 0);
}

} // namespace updraft::vm_hosts
