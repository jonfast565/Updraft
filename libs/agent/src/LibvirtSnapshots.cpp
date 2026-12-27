// Snapshots and pictures of libvirt VMs. libvirt keeps a snapshot inside the VM's own qcow2 files: every disk and the
// UEFI boot variables, and the memory of a guest that runs. So all of them must be qcow2, which create() sees to.

#include "updraft/agent/LibvirtHost.h"

#include "updraft/agent/VmFolder.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <pugixml.hpp>

#include <algorithm>
#include <filesystem>
#include <system_error>

namespace updraft::agent
{

using base::Fs;
using base::Json;
using base::Text;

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

// libvirt picks the firmware when a VM is defined; its boot variables then get a qcow2 file of their own. A libvirt that
// does not take one keeps the VM as it was, without snapshots.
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
    if (defined && std::any_of(stores.begin(), stores.end(),
                               [&](const LibvirtXml::Store& s)
                               {
                                   return s.file == file && s.format == "qcow2";
                               }))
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
    const auto o = virsh({ "snapshot-list", uuid, "--name" });

    if (!o.ok())
    {
        if (why)
        {
            *why = failure("virsh snapshot-list", o);
        }

        return std::nullopt;
    }

    std::vector<std::string> names;

    for (const std::string& line : Text::split(o.output, '\n'))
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

        const auto o = m_exec(m_qemuImg, { "info", "-U", "--output=json", s.file });
        const auto info = o.ok() ? Json::parse(o.output) : std::nullopt;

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
    VmSource s = VmHost::source(uuid);

    const auto xml = virsh({ "dumpxml", "--inactive", uuid });
    const std::string disk = LibvirtXml::disk(xml.ok() ? xml.output : std::string(), nullptr);
    const auto o = disk.empty() ? base::Process::Outcome{} : m_exec(m_qemuImg, { "info", "-U", "--output=json", disk });
    const auto info = o.ok() ? Json::parse(o.output) : std::nullopt;
    if (info)
    {
        s.diskBytes = (*info)["virtual-size"].integer().value_or(-1);
    }

    return s;
}

std::string LibvirtHost::takeSnapshot(const std::string& uuid, const std::string& name)
{
    const auto xml = virsh({ "dumpxml", "--inactive", uuid });
    const auto stores = LibvirtXml::stores(xml.ok() ? xml.output : std::string());

    if (stores.empty())
    {
        return "its disks could not be read";
    }

    if (std::any_of(stores.begin(), stores.end(),
                    [](const LibvirtXml::Store& s)
                    {
                        return s.format != "qcow2";
                    }))
    {
        return "a disk or its boot variables are not qcow2, so libvirt cannot snapshot it; make the VM anew";
    }

    // the saved memory is apart from the disks and would not be in the snapshot
    if (power(uuid) == VmPower::Suspended)
    {
        return "it is suspended: resume or stop it first";
    }

    const auto o = m_slow(m_virsh, { "-q", "-c", kUri, "snapshot-create-as", uuid, "--name", name, "--atomic" });
    return o.ok() ? std::string() : failure("virsh snapshot-create-as", o);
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

    const auto o = m_slow(m_virsh, { "-q", "-c", kUri, "snapshot-revert", uuid, name });
    return o.ok() ? std::string() : failure("virsh snapshot-revert", o);
}

std::string LibvirtHost::deleteSnapshot(const std::string& uuid, const std::string& name)
{
    const auto o = m_slow(m_virsh, { "-q", "-c", kUri, "snapshot-delete", uuid, name });
    return o.ok() ? std::string() : failure("virsh snapshot-delete", o);
}

std::string LibvirtHost::picture(const std::string& uuid, const std::string& file)
{
    const auto o = virsh({ "screenshot", uuid, "--file", file });
    return o.ok() ? std::string() : failure("virsh screenshot", o);
}

} // namespace updraft::agent
