#include "updraft/vm_hosts/ProxmoxHost.h"

#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/vm_hosts/LibvirtHost.h"
#include "updraft/vm_hosts/ProxmoxConfig.h"

#include <algorithm>
#include <charconv>
#include <functional>
#include <memory>

namespace updraft::vm_hosts
{

using base::Json;
using base::Text;

namespace
{

constexpr int kPollMs = 1000;
constexpr int kLostPolls = 30;
constexpr int kMinutes = 5;
constexpr int kCopyMinutes = 120;

} // namespace

std::string ProxmoxHost::idText(int vmid, const std::string& uuid)
{
    return std::to_string(vmid) + "/" + uuid;
}

std::optional<ProxmoxHost::Id> ProxmoxHost::idFrom(std::string_view text)
{
    const std::size_t slash = text.find('/');

    if (slash == std::string_view::npos || !ProxmoxConfig::isUuid(text.substr(slash + 1)))
    {
        return std::nullopt;
    }

    const auto vmid =
        ProxmoxConfig::number(text.substr(0, slash), ProxmoxConfig::kLowestVmid, ProxmoxConfig::kHighestVmid);

    return vmid ? std::optional<Id>({ *vmid, std::string(text.substr(slash + 1)) }) : std::nullopt;
}

bool ProxmoxHost::validNetwork(std::string_view network)
{
    const std::size_t colon = network.find(':');

    const std::string_view bridge = network.substr(0, colon);
    if (bridge.empty() || bridge.size() > 15 || !ProxmoxApi::validId(bridge))
    {
        return false;
    }

    return colon == std::string_view::npos || ProxmoxConfig::number(network.substr(colon + 1), 1, 4094).has_value();
}

// It goes into a list of options, so nothing that could start another one.
bool ProxmoxHost::validImage(std::string_view volume)
{
    const std::size_t colon = volume.find(':');

    if (colon == std::string_view::npos || !ProxmoxApi::validId(volume.substr(0, colon)) ||
        !volume.substr(colon + 1).starts_with("import/"))
    {
        return false;
    }

    const std::string_view file = volume.substr(colon + 8);

    const auto matches = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' || c == '_' ||
               c == '-';
    };

    const bool plain = std::ranges::all_of(file, matches);

    return plain && file.size() <= 128 && file.find_first_not_of(".-") == 0 &&
           (file.ends_with(".qcow2") || file.ends_with(".raw") || file.ends_with(".vmdk"));
}

// A VM suspended to disk is stopped with the lock "suspended". A paused one still holds its memory: it runs, as here.
VmPower ProxmoxHost::powerFrom(const Json& current)
{
    const std::string status = current["status"].asString();

    if (status == "running")
    {
        return VmPower::Running;
    }

    if (status != "stopped")
    {
        return VmPower::Unknown;
    }

    return current["lock"].asString() == "suspended" ? VmPower::Suspended : VmPower::Stopped;
}

// Where the VM is now (a cluster may have moved it), and proof that it is the one this agent made.
ProxmoxHost::Place ProxmoxHost::find(const std::string& text) const
{
    const auto id = idFrom(text);

    if (!id)
    {
        return { {}, {}, "the agent's record of this VM cannot be read", {} };
    }

    const auto all = m_api.get("/cluster/resources", { { "type", "vm" } });

    if (!all.ok())
    {
        return { {}, {}, all.error, {} };
    }

    for (const Json& vm : all.data.array())
    {
        const std::string node = vm["node"].asString();

        if (ProxmoxConfig::textOf(vm["vmid"]) != std::to_string(id->vmid) || vm["type"].asString() != "qemu" ||
            !ProxmoxApi::validId(node))
        {
            continue;
        }

        const std::string path = "/nodes/" + node + "/qemu/" + std::to_string(id->vmid);
        const auto config = m_api.get(path + "/config");

        if (!config.ok())
        {
            return { {}, {}, config.error, {} };
        }

        if (ProxmoxConfig::uuidFrom(config.data["smbios1"].asString()) != id->uuid)
        {
            return { {}, {}, "this number now belongs to another VM, so it was not touched", {} };
        }

        return { path, node, {}, config.data };
    }

    return { {}, {}, "Proxmox shows this token no such VM", {} };
}

// A task's id names the node it runs on: UPID:<node>:... A lost answer is asked for again; the task runs on regardless.
std::string ProxmoxHost::finished(const ProxmoxApi::Reply& started, const std::string& what, int minutes) const
{
    if (!started.ok())
    {
        return started.error;
    }

    const std::string upid = started.data.asString();
    const auto parts = Text::split(upid, ':');

    if (parts.size() < 3 || parts[0] != "UPID" || !ProxmoxApi::validId(parts[1]))
    {
        return what + ": Proxmox named no task";
    }

    const std::string path = "/nodes/" + parts[1] + "/tasks/" + base::Url::percentEncode(upid) + "/status";
    int lost = 0;
    for (int i = 0; i < minutes * 60 * 1000 / kPollMs; ++i)
    {
        const auto now = m_api.get(path);

        lost = now.ok() ? 0 : lost + 1;

        if (lost > kLostPolls)
        {
            return what + ": not known how it ended: " + now.error;
        }

        if (now.ok() && now.data["status"].asString() == "stopped")
        {
            const std::string how = now.data["exitstatus"].asString();

            return how == "OK" || how.starts_with("WARNINGS")
                       ? std::string()
                       : what + ": " +
                             (how.empty() ? "failed" : ProxmoxApi::withoutWord(Text::leftUtf16(how, 300), parts[1]));
        }

        if (m_leave && m_leave())
        {
            return what + ": the agent is quitting; Proxmox goes on with it";
        }

        m_pause(kPollMs);
    }

    return what + ": not done after " + std::to_string(minutes) + " minutes; Proxmox goes on with it";
}

std::string ProxmoxHost::act(const std::string& id, const std::string& verb, const ProxmoxApi::Form& form)
{
    const Place vm = find(id);

    return vm.error.empty() ? finished(m_api.post(vm.path + "/status/" + verb, form), verb, kMinutes) : vm.error;
}

std::string ProxmoxHost::suspend(const std::string& id)
{
    return act(id, "suspend", { { "todisk", "1" } });
}

VmPower ProxmoxHost::power(const std::string& id)
{
    const Place vm = find(id);

    if (!vm.error.empty())
    {
        return VmPower::Unknown;
    }

    const auto current = m_api.get(vm.path + "/status/current");

    return current.ok() ? powerFrom(current.data) : VmPower::Unknown;
}

std::optional<std::vector<Json>> ProxmoxHost::snapshotsAt(const std::string& path, std::string* why) const
{
    const auto all = m_api.get(path + "/snapshot");

    if (!all.ok() || !all.data.isArray())
    {
        if (why)
        {
            *why = all.ok() ? "Proxmox did not list its snapshots" : all.error;
        }

        return std::nullopt;
    }

    std::vector<Json> out;

    for (const Json& one : all.data.array())
    {
        if (one["name"].asString() != "current")
        {
            out.push_back(one);
        }
    }

    return out;
}

std::optional<std::vector<std::string>> ProxmoxHost::snapshots(const std::string& id, std::string* why)
{
    const Place vm = find(id);

    if (!vm.error.empty())
    {
        if (why)
        {
            *why = vm.error;
        }

        return std::nullopt;
    }

    const auto all = snapshotsAt(vm.path, why);

    if (!all)
    {
        return std::nullopt;
    }

    std::vector<std::string> names;

    for (const Json& one : *all)
    {
        names.push_back(one["name"].asString());
    }

    return names;
}

// The memory of a running VM goes with it, so that going back to it goes on from there.
std::string ProxmoxHost::takeSnapshot(const std::string& id, const std::string& name)
{
    const Place vm = find(id);

    if (!vm.error.empty())
    {
        return vm.error;
    }

    const auto can = m_api.get(vm.path + "/feature", { { "feature", "snapshot" } });

    if (!can.ok())
    {
        return can.error;
    }

    if (const Json& has = can.data["hasFeature"]; !has.asBool() && ProxmoxConfig::textOf(has) != "1")
    {
        return "the storage of one of its disks makes no snapshots (LVM-thin, ZFS, Ceph and qcow2 files do)";
    }

    const auto current = m_api.get(vm.path + "/status/current");

    if (!current.ok())
    {
        return current.error;
    }

    const bool runs = powerFrom(current.data) == VmPower::Running;

    return finished(m_api.post(vm.path + "/snapshot", { { "snapname", name }, { "vmstate", runs ? "1" : "0" } }),
                    "snapshot", kCopyMinutes);
}

std::string ProxmoxHost::revertTo(const std::string& id, const std::string& name)
{
    const Place vm = find(id);

    return vm.error.empty()
               ? finished(m_api.post(vm.path + "/snapshot/" + base::Url::percentEncode(name) + "/rollback"), "rollback",
                          kCopyMinutes)
               : vm.error;
}

std::string ProxmoxHost::deleteSnapshot(const std::string& id, const std::string& name)
{
    const Place vm = find(id);

    return vm.error.empty() ? finished(m_api.remove(vm.path + "/snapshot/" + base::Url::percentEncode(name), {}),
                                       "delete snapshot", kCopyMinutes)
                            : vm.error;
}

// Proxmox says what is free on the storage, and not what a VM's disks really take there.
std::optional<VmSpace> ProxmoxHost::space(const std::string& id)
{
    const Place vm = find(id);
    const std::string storage = vm.error.empty() ? ProxmoxConfig::storageOf(vm.config) : std::string();

    if (storage.empty())
    {
        return std::nullopt;
    }

    const auto room = m_api.get("/nodes/" + vm.node + "/storage/" + storage + "/status");
    const auto all = snapshotsAt(vm.path, nullptr);
    const auto free = room.data["avail"].integer();

    if (!room.ok() || !all || !free)
    {
        return std::nullopt;
    }

    VmSpace out;
    out.measured = false;
    out.freeBytes = *free;
    out.memoryBytes =
        std::int64_t(ProxmoxConfig::number(ProxmoxConfig::textOf(vm.config["memory"]), 1, ProxmoxConfig::kHighestVmid)
                         .value_or(0)) *
        1024 * 1024;

    out.states.emplace();

    for (const Json& one : *all)
    {
        const bool with = one["vmstate"].asBool() || ProxmoxConfig::textOf(one["vmstate"]) == "1";
        const std::int64_t state = with ? std::max<std::int64_t>(out.memoryBytes, 1) : 0;

        (*out.states)[one["name"].asString()] = state;
        out.snapshotBytes += state;
    }

    return out;
}

// How much is free is for the storage to say, which refuses a copy that does not fit.
// Those on the configured node that the token may see.
std::optional<std::vector<VmOther>> ProxmoxHost::others(std::string* why)
{
    const auto api = m_api.get(nodePath() + "/qemu");

    if (!api.ok() || !api.data.isArray())
    {
        *why = api.ok() ? "Proxmox did not list its VMs" : api.error;

        return std::nullopt;
    }

    std::vector<VmOther> all;

    for (const Json& vm : api.data.array())
    {
        const auto vmid = ProxmoxConfig::number(ProxmoxConfig::textOf(vm["vmid"]), ProxmoxConfig::kLowestVmid,
                                                ProxmoxConfig::kHighestVmid);
        if (vmid)
        {
            all.push_back({ vm["name"].asString(), std::to_string(*vmid), {}, powerFrom(vm) });
        }
    }

    return all;
}

// Its number alone would fit another VM once this one is gone, so one without a hardware UUID is left alone.
std::string ProxmoxHost::adopt(const VmOther& vm, std::string* why)
{
    const auto vmid = ProxmoxConfig::number(vm.templateRef, ProxmoxConfig::kLowestVmid, ProxmoxConfig::kHighestVmid);
    const auto config = m_api.get(nodePath() + "/qemu/" + (vmid ? std::to_string(*vmid) : "0") + "/config");

    if (!vmid || !config.ok())
    {
        *why = vmid ? config.error : "Proxmox did not say its number";

        return {};
    }

    if (ProxmoxConfig::textOf(config.data["template"]) == "1")
    {
        *why = "it is a template, which never runs";

        return {};
    }

    const std::string uuid = ProxmoxConfig::uuidFrom(config.data["smbios1"].asString());

    if (uuid.empty())
    {
        *why = "it has no hardware UUID (smbios1), so it can't be told from others";

        return {};
    }

    return idText(*vmid, uuid);
}

VmSource ProxmoxHost::source(const std::string& id)
{
    const Place vm = find(id);

    return vm.error.empty() ? VmSource{ ProxmoxConfig::diskBytes(vm.config), -1, -1 } : VmSource{};
}

std::string ProxmoxHost::remove(const std::string& id)
{
    const Place vm = find(id);

    if (!vm.error.empty())
    {
        return vm.error;
    }

    const auto current = m_api.get(vm.path + "/status/current");

    if (!current.ok())
    {
        return current.error;
    }

    const VmPower power = powerFrom(current.data);

    if (power == VmPower::Unknown)
    {
        return "Proxmox did not say clearly what the VM is doing, so it was not deleted";
    }

    if (power == VmPower::Running)
    {
        if (const std::string why = finished(m_api.post(vm.path + "/status/stop"), "stop", kMinutes); !why.empty())
        {
            return why;
        }
    }

    // only the disks its description names: others with its number may be somebody's
    return finished(m_api.remove(vm.path, { { "purge", "1" }, { "destroy-unreferenced-disks", "0" } }), "delete",
                    kMinutes);
}

// Proxmox lets two VMs have one name. "" = free. The cluster's list has a new VM's name only after some seconds, the
// node's own list at once.
std::string ProxmoxHost::nameTaken(const std::string& name) const
{
    for (const auto& all : { m_api.get("/cluster/resources", { { "type", "vm" } }), m_api.get(nodePath() + "/qemu") })
    {
        if (!all.ok())
        {
            return all.error;
        }

        const auto& list = all.data.array();

        const auto matches = [&](const Json& vm)
        {
            return vm["name"].asString() == name;
        };

        if (std::ranges::any_of(list, matches))
        {
            return "exists";
        }
    }

    return {};
}

// The machine types a node offers tell its architecture, which its status shows to administrators only.
std::string ProxmoxHost::wrongArch(const std::string& arch) const
{
    const auto machines = m_api.get(nodePath() + "/capabilities/qemu/machines");

    if (!machines.ok())
    {
        return machines.error;
    }

    const auto& list = machines.data.array();

    const auto has = [&](const char* type)
    {
        const auto matches = [&](const Json& m)
        {
            return m["type"].asString() == type;
        };

        return std::ranges::any_of(list, matches);
    };

    const std::string runs = has("q35") ? "amd64" : has("virt") ? "arm64" : "";

    if (runs.empty())
    {
        return "Proxmox did not say which architecture the node has";
    }

    return runs == arch ? std::string() : "the node runs " + runs + " VMs";
}

std::string ProxmoxHost::freeNumber(int* vmid) const
{
    const auto next = m_api.get("/cluster/nextid");

    if (!next.ok())
    {
        return next.error;
    }

    const auto currentNumber = ProxmoxConfig::number(ProxmoxConfig::textOf(next.data), ProxmoxConfig::kLowestVmid,
                                                     ProxmoxConfig::kHighestVmid);

    if (!currentNumber)
    {
        return "Proxmox gave no free VM number";
    }

    *vmid = *currentNumber;

    return {};
}

VmCreated ProxmoxHost::create(const VmCreate& c)
{
    if (const std::string why = nameTaken(c.entry.name); !why.empty())
    {
        return why == "exists" ? VmCreated{ {}, {}, "exists", "Proxmox already has a VM called " + c.entry.name }
                               : VmCreated{ {}, {}, "tool", why };
    }

    return c.entry.spec ? fromSpec(c) : fromTemplate(c);
}

// Windows has no driver for virtio disks and network cards by itself. Without a CPU named, the API picks one that is
// too old for RHEL 9; this is what Proxmox's own page picks.
ProxmoxApi::Form ProxmoxHost::specForm(const VmCreate& c, const std::string& uuid) const
{
    const fleet::VmSpec& spec = *c.entry.spec;

    const bool windows = spec.guest == "windows";
    const std::string disk = windows ? "sata0" : "scsi0";
    ProxmoxApi::Form form
    {
        { "name", c.entry.name },
        { "smbios1", "uuid=" + uuid },
        { "ostype", windows ? "win11" : "l26" },
        { "bios", "ovmf" },
        { "machine", spec.arch == "arm64" ? "virt" : "q35" },
        { "efidisk0", m_server.storage + ":1,efitype=4m,pre-enrolled-keys=0" },
        { "cores", std::to_string(spec.cpus) },
        { "memory", std::to_string(spec.memoryMib) },
        { "agent", "1" },
        { "scsihw", "virtio-scsi-pci" },
        {
            disk, m_server.storage + ":" +
                      (c.image.empty() ? std::to_string(spec.diskGib) : "0,import-from=" + c.image)
        },
        {
            "net0", ProxmoxConfig::netValue(windows ? "e1000e" : "virtio", c.entry.mac,
                                            c.network.on("proxmox"))
        },
        { "serial0", "socket" },
        { "boot", "order=" + disk + ";net0" }
    };

    if (spec.arch == "amd64")
    {
        form.push_back({ "cpu", "x86-64-v2-AES" });
    }

    if (!m_server.pool.empty())
    {
        form.push_back({ "pool", m_server.pool });
    }

    return form;
}

VmCreated ProxmoxHost::fromSpec(const VmCreate& c)
{
    if (const std::string why = wrongArch(c.entry.spec->arch); !why.empty())
    {
        return { {}, {}, "tool", why };
    }

    int vmid = 0;

    if (const std::string why = freeNumber(&vmid); !why.empty())
    {
        return { {}, {}, "tool", why };
    }

    const std::string id = idText(vmid, LibvirtHost::newUuid());
    ProxmoxApi::Form form = specForm(c, idFrom(id)->uuid);

    form.push_back({ "vmid", std::to_string(vmid) });

    std::string why =
        finished(m_api.post(nodePath() + "/qemu", form), "create", c.image.empty() ? kMinutes : kCopyMinutes);
    const bool unfinished = goesOn(why);
    const Place made = find(id); // by the UUID chosen here: also there when the answer got lost

    if (!made.error.empty())
    {
        return { {}, {}, "tool", why.empty() ? made.error : why };
    }

    if (why.empty() && !c.image.empty()) // Proxmox takes the image's own size; it never makes a disk smaller
    {
        why = finished(
            m_api.put(made.path + "/resize",
            {
                { "disk", c.entry.spec->guest == "windows" ? "sata0" : "scsi0" },
                { "size", std::to_string(c.entry.spec->diskGib) + "G" }
            }),
            "resize", kMinutes);
    }

    if (!why.empty())
    {
        return { id, {}, "tool", why, unfinished };
    }

    return { id, ProxmoxConfig::macFrom(made.config["net0"].asString()), {}, {} };
}

std::string ProxmoxHost::notATemplate(const std::string& path) const
{
    const auto state = m_api.get(path + "/status/current");

    if (!state.ok())
    {
        return state.error;
    }

    return powerFrom(state.data) == VmPower::Stopped ? "" : "the original must be off";
}

// The template's card keeps its kind; further cards are taken out, since a command names one network.
std::string ProxmoxHost::setCard(const std::string& path, const Json& config, const VmCreate& c) const
{
    ProxmoxApi::Form set
    {
        {
            "net0", ProxmoxConfig::netValue(ProxmoxConfig::modelFrom(config["net0"].asString()),
                                            c.entry.mac, c.network.on("proxmox"))
        }
    };

    std::string others;

    for (int i = 1; i < 32; ++i)
    {
        if (const std::string card = "net" + std::to_string(i); config.contains(card))
        {
            others += (others.empty() ? "" : ",") + card;
        }
    }

    if (!others.empty())
    {
        set.push_back({ "delete", others });
    }

    return finished(m_api.post(path + "/config", set), "configure", kMinutes);
}

std::string ProxmoxHost::original(const VmCreate& c, std::string* path) const
{
    if (!c.sourceId.empty())
    {
        const Place vm = find(c.sourceId);
        *path = vm.path;

        return vm.error;
    }

    const auto source = ProxmoxConfig::number(c.templateRef, ProxmoxConfig::kLowestVmid, ProxmoxConfig::kHighestVmid);

    if (!source)
    {
        return "a Proxmox template is named by its VM number";
    }

    *path = nodePath() + "/qemu/" + std::to_string(*source);

    return {};
}

bool ProxmoxHost::goesOn(const std::string& why)
{
    return Text::contains(why, "Proxmox goes on with it") || Text::contains(why, "not known how it ended");
}

ProxmoxApi::Form ProxmoxHost::cloneForm(int vmid, const std::string& name) const
{
    ProxmoxApi::Form form
    {
        { "newid", std::to_string(vmid) },
        { "name", name },
        { "full", "1" },
        { "storage", m_server.storage }
    };

    if (!m_server.pool.empty())
    {
        form.push_back({ "pool", m_server.pool });
    }

    return form;
}

// Proxmox gives a copy a UUID of its own, which is read once the copy was made (or half made).
VmCreated ProxmoxHost::fromTemplate(const VmCreate& c)
{
    std::string from;
    std::string why = original(c, &from);

    if (!why.empty())
    {
        return { {}, {}, "tool", why };
    }

    const std::string node = from.substr(0, from.rfind('/')); // /nodes/<node>/qemu
    int vmid = 0;

    why = notATemplate(from);

    if (why.empty())
    {
        why = freeNumber(&vmid);
    }

    if (!why.empty())
    {
        return { {}, {}, "tool", why };
    }

    const auto started = m_api.post(from + "/clone", cloneForm(vmid, c.entry.name));

    if (!started.ok())
    {
        return { {}, {}, "tool", started.error };
    }

    why = finished(started, "clone", kCopyMinutes);

    const std::string path = node + "/" + std::to_string(vmid);
    const bool unfinished = goesOn(why);
    const auto made = m_api.get(path + "/config");
    const std::string uuid = made.data["name"].asString() == c.entry.name
                                 ? ProxmoxConfig::uuidFrom(made.data["smbios1"].asString())
                                 : std::string();

    if (uuid.empty())
    {
        return
        {
            {},
            {},
            "tool",
            !why.empty() ? why
            : made.ok()  ? "the copy has no hardware UUID, so it cannot be told from others"
                         : made.error,
            unfinished
        };
    }

    if (why.empty())
    {
        why = setCard(path, made.data, c);
    }

    if (!why.empty())
    {
        return { idText(vmid, uuid), {}, "tool", why, unfinished };
    }

    const auto now = m_api.get(path + "/config");
    return
    {
        idText(vmid, uuid), ProxmoxConfig::macFrom(now.data["net0"].asString()), now.ok() ? "" : "tool", now.error,
        false
    };
}

std::shared_ptr<VmHost> ProxmoxHost::real(const VmSettings& settings, const std::function<bool()>& leave)
{
    return std::make_shared<ProxmoxHost>(settings.proxmox, ProxmoxApi::overHttps(settings.proxmox), leave);
}

// An image there is a volume of the server, and no seed disk can be made for it.
std::string ProxmoxHost::imageRefusal(const VmSettings::Image& image) const
{
    if (image.proxmox.empty())
    {
        return "image";
    }

    return image.seed.empty() ? "" : "image-seed";
}

} // namespace updraft::vm_hosts
