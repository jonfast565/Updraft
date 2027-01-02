#include "updraft/fleet/Vms.h"

#include "EntryCheck.h"
#include "EntryReader.h"
#include "updraft/fleet/VmEntry.h"
#include "VmsOpName.h"

#include <algorithm>
#include <map>

namespace updraft::fleet
{

using base::Json;

namespace
{

const VmsOpName kOps[] =
{
    {
        VmEntry::Op::Create,
        "create"
    },
    {
        VmEntry::Op::Start,
        "start"
    },
    {
        VmEntry::Op::Stop,
        "stop"
    },
    {
        VmEntry::Op::Shutdown,
        "shutdown"
    },
    {
        VmEntry::Op::Reset,
        "reset"
    },
    {
        VmEntry::Op::Suspend,
        "suspend"
    },
    {
        VmEntry::Op::Resume,
        "resume"
    },
    {
        VmEntry::Op::Delete,
        "delete"
    },
    {
        VmEntry::Op::Snapshot,
        "snapshot"
    },
    {
        VmEntry::Op::Revert,
        "revert"
    },
    {
        VmEntry::Op::DeleteSnapshot,
        "delete-snapshot"
    },
    {
        VmEntry::Op::Adopt,
        "adopt"
    },
    {
        VmEntry::Op::Keep,
        "keep"
    },
    {
        VmEntry::Op::Release,
        "release"
    },
    {
        VmEntry::Op::PausePool,
        "pause-pool"
    },
    {
        VmEntry::Op::ResumePool,
        "resume-pool"
    }
};

}

bool Vms::hex(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

int Vms::hexValue(char c)
{
    return c <= '9' ? c - '0' : c - 'a' + 10;
}

const std::vector<VmEntry::Op>& Vms::ops()
{
    static const std::vector<VmEntry::Op> all = []
    {
        std::vector<VmEntry::Op> out;

        for (const auto& o : kOps)
        {
            out.push_back(o.op);
        }

        return out;
    }();

    return all;
}

const std::vector<std::string>& Vms::archs()
{
    static const std::vector<std::string> all{ "arm64", "amd64" };

    return all;
}

const std::vector<std::string>& Vms::guests()
{
    static const std::vector<std::string> all{ "debian", "ubuntu", "rhel", "windows", "other" };

    return all;
}

const std::vector<std::string>& Vms::hypervisors()
{
    static const std::vector<std::string> all
    {
        "fusion", "utm", "libvirt", "hyperv", "tart", "virtualbox", "proxmox", "qemu"
    };

    return all;
}

bool Vms::knownHypervisor(std::string_view name)
{
    return EntryReader::oneOf(hypervisors(), std::string(name));
}

std::string Vms::hypervisorList()
{
    return EntryCheck::choices(hypervisors());
}

bool Vms::hostArchOnly(std::string_view hypervisor)
{
    return hypervisor == "hyperv" || hypervisor == "tart" || hypervisor == "virtualbox";
}

bool Vms::overNetwork(std::string_view hypervisor)
{
    return hypervisor == "proxmox";
}

bool Vms::installsEmpty(std::string_view hypervisor)
{
    return hypervisor != "tart";
}

// Hyper-V and Proxmox start an empty VM from the network by themselves (and the boot disk is made on the agent's
// machine, which is not Proxmox's); iPXE does not run on Tart; where a VirtualBox VM's disks are attached is its
// template's own.
std::vector<std::string> Vms::bootsFor(std::string_view hypervisor, bool fromTemplate)
{
    const bool diskOnly = hypervisor == "hyperv" || hypervisor == "proxmox" || hypervisor == "tart" ||
                          (hypervisor == "virtualbox" && fromTemplate);

    return diskOnly ? std::vector<std::string>{ "disk" } : std::vector<std::string>{ "ipxe-disk", "disk" };
}

// Windows 11's own minimums
FieldRange Vms::memoryFor(std::string_view guest)
{
    return { guest == "windows" ? 4096 : kMemoryMib.least, kMemoryMib.most };
}

FieldRange Vms::diskFor(std::string_view guest)
{
    return { guest == "windows" ? 64 : kDiskGib.least, kDiskGib.most };
}

bool Vms::validName(std::string_view name)
{
    if (name.empty() || name.size() > 40 || !(name.front() >= 'a' && name.front() <= 'z') || name.back() == '-')
    {
        return false;
    }

    const auto matches = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
    };

    return std::all_of(name.begin(), name.end(), matches);
}

bool Vms::validOtherName(std::string_view name)
{
    const auto matches = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
    };

    return !name.empty() && name.size() <= 200 && std::none_of(name.begin(), name.end(), matches);
}

bool Vms::validSnapshotName(std::string_view name)
{
    return name.size() <= 32 && validName(name);
}

bool Vms::usesSnapshot(VmEntry::Op op)
{
    return op == VmEntry::Op::Snapshot || needsConfirmation(op);
}

bool Vms::isForPool(VmEntry::Op op)
{
    return op == VmEntry::Op::PausePool || op == VmEntry::Op::ResumePool;
}

// As PoolKeeper's VMs are called: build-<pool>-<12 hex digits>.
bool Vms::isBuildName(std::string_view name)
{
    constexpr std::size_t kMark = 12;

    return name.starts_with("build-") && name.size() > 6 + kMark + 1 && name[name.size() - kMark - 1] == '-' &&
           std::ranges::all_of(name.substr(name.size() - kMark), &Vms::hex);
}

bool Vms::needsConfirmation(VmEntry::Op op)
{
    return op == VmEntry::Op::Revert || op == VmEntry::Op::DeleteSnapshot;
}

std::string Vms::warning(const VmEntry& e)
{
    if (e.op == VmEntry::Op::DeleteSnapshot)
    {
        return "Deleting the snapshot " + e.snapshot + " of " + e.name +
               " cannot be undone: the VM keeps its present state, but can no longer go back to that one.";
    }

    if (e.op != VmEntry::Op::Revert)
    {
        return {};
    }

    return "Everything that happened in " + e.name + " since the snapshot " + e.snapshot +
           " was taken is lost for good. If the VM is running it is powered off first, "
           "without shutting down. Commands it already ran and that are still valid may run in it again, because its agent is reverted too.";
}

std::string Vms::copyReason(std::string_view code)
{
    static const std::map<std::string_view, const char*> reasons
    {
        {
            "no-source",
            "there is no VM of that name to copy: one the agent made, or with vms.copy_any one of the host's own"
        },
        {
            "copy-off",
            "the host's owner does not allow copying VMs that the agent did not make (vms.copy_any)"
        },
        {
            "source-ambiguous",
            "the host has more than one VM of that name"
        },
        {
            "source-hypervisor",
            "the VM to copy is on another hypervisor"
        },
        {
            "source-on",
            "the VM to copy is running or suspended: shut it down first"
        },
        {
            "source-disk",
            "the disk of the VM to copy is larger than the owner allows"
        },
        {
            "source-state",
            "the hypervisor did not say clearly what the VM to copy is doing, so nothing was copied"
        },
        {
            "disk-space",
            "too little free disk space on the VM host"
        },
        {
            "image",
            "the host's owner listed no image of that name for this hypervisor"
        },
        {
            "image-file",
            "the image cannot be used: it is missing, damaged, of another format or refers to another file"
        },
        {
            "image-size",
            "the image holds a larger disk than was asked for"
        },
        {
            "image-seed",
            "the image's seed file cannot be used on this hypervisor, or cannot be read"
        },
    };

    const auto it = reasons.find(code);

    return it == reasons.end() ? std::string() : it->second;
}

std::string Vms::snapshotReason(std::string_view code)
{
    static const std::map<std::string_view, const char*> reasons
    {
        {
            "snapshots-unsupported",
            "snapshots work on VMware Fusion, libvirt and Proxmox VE only"
        },
        {
            "snapshots-off",
            "the machine's owner turned snapshots off (vms.max_snapshots is 0)"
        },
        {
            "snapshot-limit",
            "the owner's limit on snapshots, or on the space they and the VM may use, is reached; delete one first"
        },
        {
            "snapshot-exists",
            "the VM already has a snapshot of that name"
        },
        {
            "no-snapshot",
            "the VM has no snapshot of that name"
        },
        {
            "snapshot-ambiguous",
            "the VM has more than one snapshot of that name"
        },
        {
            "vm-running",
            "the VM is running: stop or suspend it first"
        },
        {
            "vm-state",
            "the hypervisor did not say clearly what state the VM or its snapshots are in, so nothing was changed"
        },
        {
            "disk-space",
            "too little free disk space on the VM host"
        },
    };

    const auto it = reasons.find(code);

    return it == reasons.end() ? std::string() : it->second;
}

std::string Vms::powerReason(std::string_view code)
{
    static const std::map<std::string_view, const char*> reasons
    {
        {
            "shutdown-unsupported",
            "this hypervisor can't ask the system in a VM to shut down; power it off"
        },
        {
            "reset-unsupported",
            "this hypervisor can't reset a VM; power it off and start it"
        },
        {
            "still-on",
            "the system in the VM was asked to shut down and still runs; it may be waiting for somebody, or hang"
        },
    };

    const auto it = reasons.find(code);

    return it == reasons.end() ? std::string() : it->second;
}

std::string Vms::keepReason(std::string_view code)
{
    static const std::map<std::string_view, const char*> reasons
    {
        {
            "permanent",
            "the VM is permanent and can't be deleted; release it first"
        },
        {
            "not-permanent",
            "the VM is not permanent, so there is nothing to release"
        },
        {
            "adopt-off",
            "the host's owner does not let the agent manage VMs it did not make (vms.manage_others)"
        },
        {
            "adopt-unsupported",
            "only VMs on Proxmox VE can be taken over"
        },
        {
            "adopted-already",
            "the agent manages this VM already, under another name"
        },
        {
            "no-such-vm",
            "the host shows the agent no VM of that name"
        },
        {
            "build-vm",
            "that VM belongs to a build pool of this machine, or its name is kept for one"
        },
        {
            "no-pool",
            "this machine has no build pool of that name"
        },
        {
            "pools-alone",
            "pausing a build pool can't go with other work on VMs in one command"
        },
    };

    const auto it = reasons.find(code);

    return it == reasons.end() ? std::string() : it->second;
}

std::string Vms::reason(std::string_view code)
{
    for (const auto& known : { &Vms::snapshotReason, &Vms::powerReason, &Vms::keepReason })
    {
        if (std::string text = known(code); !text.empty())
        {
            return text;
        }
    }

    return copyReason(code);
}

bool Vms::validMac(std::string_view hypervisor, std::string_view mac)
{
    if (mac.size() != 17)
    {
        return false;
    }

    for (std::size_t i = 0; i < 17; ++i)
    {
        if (i % 3 == 2 ? mac[i] != ':' : !hex(mac[i]))
        {
            return false;
        }
    }

    if (hexValue(mac[1]) & 1)
    {
        return false; // multicast
    }

    if (mac == "00:00:00:00:00:00")
    {
        return false;
    }

    // Fusion takes a static MAC only from its own range: 00:50:56, then a fourth byte up to 3f
    return hypervisor != "fusion" || (mac.substr(0, 9) == "00:50:56:" && hexValue(mac[9]) <= 3);
}

std::string Vms::opName(VmEntry::Op op)
{
    for (const auto& o : kOps)
    {
        if (o.op == op)
        {
            return o.name;
        }
    }

    return {};
}

std::optional<VmEntry::Op> Vms::opFromName(std::string_view name)
{
    for (const auto& o : kOps)
    {
        if (name == o.name)
        {
            return o.op;
        }
    }

    return std::nullopt;
}

std::string Vms::describe(const VmEntry& e)
{
    if (e.op == VmEntry::Op::Snapshot)
    {
        return "snapshot " + e.name + " as " + e.snapshot;
    }

    if (e.op == VmEntry::Op::Revert)
    {
        return "revert " + e.name + " to " + e.snapshot;
    }

    if (e.op == VmEntry::Op::DeleteSnapshot)
    {
        return "delete-snapshot " + e.snapshot + " of " + e.name;
    }

    if (e.op == VmEntry::Op::Adopt)
    {
        return "adopt “" + e.fromVm + "” as " + e.name;
    }

    return opName(e.op) + " " + e.name;
}

void Vms::setNew(const VmEntry& e, Json* json)
{
    json->set("hypervisor", e.hypervisor)
        .set("mac", e.mac)
        .set("network", e.network)
        .set("boot", e.boot)
        .set("start", e.start);

    if (!e.templateName.empty())
    {
        json->set("template", e.templateName);
    }

    if (!e.copyOf.empty())
    {
        json->set("copy_of", e.copyOf);
    }

    if (!e.image.empty())
    {
        json->set("image", e.image);
    }

    if (!e.fromVm.empty())
    {
        json->set("from_vm", e.fromVm);
    }

    if (!e.spec)
    {
        return;
    }

    json->set("spec", Json()
                          .set("arch", e.spec->arch)
                          .set("cpus", e.spec->cpus)
                          .set("memory_mib", e.spec->memoryMib)
                          .set("disk_gib", e.spec->diskGib)
                          .set("guest", e.spec->guest));
}

Json Vms::toJson(const Vms& v)
{
    Json list = Json::Array{};

    for (const VmEntry& e : v.vms)
    {
        Json json;

        json.set("op", opName(e.op)).set("name", e.name);

        if (usesSnapshot(e.op) || !e.snapshot.empty())
        {
            json.set("snapshot", e.snapshot);
        }

        if (e.op == VmEntry::Op::Create)
        {
            setNew(e, &json);
        }

        if (e.op == VmEntry::Op::Adopt)
        {
            json.set("hypervisor", e.hypervisor).set("from_vm", e.fromVm);
        }

        list.push(std::move(json));
    }

    return list;
}

FieldProblems Vms::check(const VmEntry& e)
{
    return EntryCheck(e).run();
}

FieldProblems Vms::check(const Vms& v, std::size_t index)
{
    const VmEntry& entry = v.vms[index];
    FieldProblems out = check(entry);

    const auto twice = [&](std::string VmEntry::* field)
    {
        const auto matches = [&](const VmEntry& o)
        {
            return o.*field == entry.*field;
        };

        return !(entry.*field).empty() && std::count_if(v.vms.begin(), v.vms.end(), matches) > 1;
    };

    if (twice(&VmEntry::name))
    {
        out.push_back({ "name", "is given twice" });
    }

    const auto files = [&](const VmEntry& o)
    {
        return &o != &entry && o.op == VmEntry::Op::Create && !entry.mac.empty() && o.mac == entry.mac;
    };

    if (entry.op == VmEntry::Op::Create && std::any_of(v.vms.begin(), v.vms.end(), files))
    {
        out.push_back({ "mac", "gives two machines the MAC " + entry.mac });
    }

    return out;
}

bool Vms::read(const Json& list, Vms* out, std::string* why)
{
    if (!list.isArray() || list.array().empty() || list.size() > kMaxVms)
    {
        return EntryReader::refuse(why, "vms must list 1 to 32 virtual machines");
    }

    const auto at = [](std::size_t i)
    {
        return "vms[" + std::to_string(i) + "]";
    };

    Vms vms;

    for (std::size_t i = 0; i < list.size(); ++i)
    {
        VmEntry entry;

        if (!EntryReader(list[i], at(i)).read(&entry, why))
        {
            return false;
        }

        vms.vms.push_back(std::move(entry));
    }

    for (std::size_t i = 0; i < vms.vms.size(); ++i)
    {
        if (const FieldProblems wrong = check(vms, i); !wrong.empty())
        {
            return EntryReader::refuse(why, at(i) + "." + wrong[0].field + " " + wrong[0].text);
        }
    }

    *out = std::move(vms);

    return true;
}

} // namespace updraft::fleet
