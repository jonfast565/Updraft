#include "updraft/fleet/Vms.h"

#include <algorithm>
#include <map>
#include <set>

namespace updraft::fleet
{

using base::Json;

namespace
{

struct OpName
{
    VmEntry::Op op;
    const char* name;
};

const OpName kOps[] =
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
    }
};

bool refuse(std::string* why, const std::string& msg)
{
    if (why)
    {
        *why = msg;
    }

    return false;
}

bool oneOf(const std::vector<std::string>& list, const std::string& s)
{
    return std::find(list.begin(), list.end(), s) != list.end();
}

bool hex(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

int hexValue(char c)
{
    return c <= '9' ? c - '0' : c - 'a' + 10;
}

// "a, b or c"
std::string choices(const std::vector<std::string>& all)
{
    std::string out;

    for (std::size_t i = 0; i < all.size(); ++i)
    {
        out += (i == 0 ? "" : i + 1 == all.size() ? " or " : ", ") + all[i];
    }

    return out;
}

// Reads one entry as it is written: which keys belong to its operation, and what kind of value each has. What a value
// may be is Vms::check's to say, so a form and the parser agree.
class EntryReader
{
public:
    EntryReader(const Json& e, std::string at)
        : m_e(e),
          m_at(std::move(at))
    {}

    bool read(VmEntry* out, std::string* why)
    {
        if (!m_e.isObject())
        {
            return refuse(why, m_at + " must be an object");
        }

        const auto op = Vms::opFromName(m_e["op"].asString());

        if (!op)
        {
            return refuse(
                why,
                m_at + ".op must be create, start, stop, suspend, resume, delete, snapshot, revert or delete-snapshot");
        }

        out->op = *op;
        out->name = m_e["name"].asString();
        out->snapshot = m_e["snapshot"].asString();

        if (Vms::usesSnapshot(out->op))
        {
            return only({ "op", "name", "snapshot" }, "the snapshot ops name the VM and the snapshot", why);
        }

        if (m_e.contains("snapshot"))
        {
            return refuse(why, m_at + ": snapshot is only for snapshot, revert and delete-snapshot");
        }

        if (out->op != VmEntry::Op::Create)
        {
            return only({ "op", "name" }, "the other ops name the VM", why);
        }

        return create(out, why);
    }

private:
    bool only(const std::vector<std::string>& keys, const char* because, std::string* why) const
    {
        for (const auto& [key, v] : m_e.object())
        {
            if (!oneOf(keys, key))
            {
                return refuse(why, m_at + ": " + key + " is only for create (" + because + ")");
            }
        }

        return true;
    }

    bool create(VmEntry* out, std::string* why) const
    {
        out->hypervisor = m_e["hypervisor"].asString();
        out->templateName = m_e["template"].asString();
        out->copyOf = m_e["copy_of"].asString();
        out->image = m_e["image"].asString();
        out->fromVm = m_e["from_vm"].asString();
        out->mac = m_e["mac"].asString();
        out->network = m_e["network"].asString();

        if (m_e.contains("boot"))
        {
            out->boot = m_e["boot"].asString();
        }

        if (int(m_e.contains("template")) + int(m_e.contains("copy_of")) + int(m_e.contains("from_vm")) +
                int(m_e.contains("spec")) >
            1)
        {
            return refuse(why, m_at + " needs either a template or a spec or copy_of or from_vm, not two of them");
        }

        if (m_e.contains("from_vm") && out->fromVm.empty())
        {
            return refuse(why, m_at + ".from_vm must be the name of a VM on the host");
        }

        if (m_e.contains("image") && (!m_e.contains("spec") || out->image.empty()))
        {
            return refuse(why, m_at + ".image must name an image, beside a spec");
        }

        if (m_e.contains("start") && !m_e["start"].isBool())
        {
            return refuse(why, m_at + ".start must be true or false");
        }

        out->start = m_e["start"].asBool(true);

        if (!m_e.contains("spec"))
        {
            return true;
        }

        if (!m_e["spec"].isObject())
        {
            return refuse(why, m_at + ".spec must be an object");
        }

        out->spec = spec(m_e["spec"]);
        return true;
    }

    static VmSpec spec(const Json& s)
    {
        VmSpec v;

        if (s.contains("arch"))
        {
            v.arch = s["arch"].asString();
        }

        if (s.contains("guest"))
        {
            v.guest = s["guest"].asString();
        }

        number(s, "cpus", &v.cpus);
        number(s, "memory_mib", &v.memoryMib);
        number(s, "disk_gib", &v.diskGib);
        return v;
    }

    // What is no whole number, or too large for one, becomes a value no field may have.
    static void number(const Json& s, const char* key, int* out)
    {
        if (!s.contains(key))
        {
            return;
        }

        const std::int64_t n = s[key].integer().value_or(-1);
        *out = n < 0 || n > 1'000'000'000 ? -1 : int(n);
    }

    const Json& m_e;
    std::string m_at;
};

// The rules for one entry, field by field.
class EntryCheck
{
public:
    explicit EntryCheck(const VmEntry& e)
        : m_e(e)
    {}

    FieldProblems run()
    {
        need(Vms::validName(m_e.name), "name", "must be 1-40 lower-case letters, digits and -, starting with a letter");

        if (Vms::usesSnapshot(m_e.op))
        {
            need(Vms::validSnapshotName(m_e.snapshot), "snapshot",
                 "must be 1-32 lower-case letters, digits and -, starting with a letter");
        }

        if (m_e.op == VmEntry::Op::Create)
        {
            create();
        }

        return std::move(m_out);
    }

private:
    void need(bool ok, const char* field, const std::string& text)
    {
        if (!ok)
        {
            m_out.push_back({ field, text });
        }
    }

    void create()
    {
        need(Vms::knownHypervisor(m_e.hypervisor), "hypervisor", "must be " + Vms::hypervisorList());

        if (!m_e.fromVm.empty())
        {
            need(Vms::validOtherName(m_e.fromVm), "from_vm",
                 "must be the name of a VM on the host, one line of up to 200 characters");
        }
        else if (!m_e.copyOf.empty())
        {
            copy();
        }
        else if (!m_e.spec)
        {
            need(Vms::validName(m_e.templateName), "template",
                 "must be a template name the owner listed (a VM needs either a template or a spec, or copy_of)");
        }
        else
        {
            spec(*m_e.spec);
        }

        boot();
        need(Vms::validMac(m_e.hypervisor, m_e.mac), "mac",
             std::string("must be a lower-case unicast MAC") +
                 (m_e.hypervisor == "fusion" ? " from 00:50:56:00:00:00 to 00:50:56:3f:ff:ff" : ""));
        need(Vms::validName(m_e.network), "network", "must name one of the owner's networks");
    }

    void copy()
    {
        need(Vms::validName(m_e.copyOf), "copy_of", "must be the name of a VM the agent made");
        need(m_e.copyOf != m_e.name, "copy_of", "is the new VM itself");
        need(m_e.templateName.empty() && !m_e.spec, "copy_of", "cannot go with a template or a spec");
    }

    void spec(const VmSpec& s)
    {
        need(m_e.templateName.empty(), "template", "cannot go with a spec: a VM needs either a template or a spec");
        // iPXE crashes a VM under Apple's firmware, which has no network boot of its own, so nothing could install an empty one
        need(Vms::installsEmpty(m_e.hypervisor), "template",
             "is missing: it needs a template on " + m_e.hypervisor + ", where an empty VM cannot install itself");
        // QEMU's arm64 machine has no disk Windows can use by itself
        const bool amdOnly = s.guest == "windows" && (m_e.hypervisor == "libvirt" || m_e.hypervisor == "proxmox");
        need(m_e.image.empty() || Vms::validName(m_e.image), "image", "must be an image name the owner listed");
        need(oneOf(Vms::archs(), s.arch), "spec.arch", "must be " + choices(Vms::archs()));
        need(!amdOnly || s.arch != "arm64", "spec.arch",
             "is not possible: windows on " + m_e.hypervisor + " needs arch amd64");
        need(oneOf(Vms::guests(), s.guest), "spec.guest", "must be " + choices(Vms::guests()));
        need(Vms::kCpus.holds(s.cpus), "spec.cpus", "must be " + Vms::kCpus.text());
        size("spec.memory_mib", s.memoryMib, Vms::memoryFor(s.guest), Vms::kMemoryMib);
        size("spec.disk_gib", s.diskGib, Vms::diskFor(s.guest), Vms::kDiskGib);
    }

    void size(const char* field, int n, FieldRange range, FieldRange usual)
    {
        need(range.holds(n), field,
             "must be " + range.text() + (range.least > usual.least ? ": windows needs that much" : ""));
    }

    void boot()
    {
        if (!m_e.copyOf.empty() || !m_e.fromVm.empty())
        {
            return need(m_e.boot == "disk", "boot", "must be disk for a copy, which has its system already");
        }

        if (!m_e.image.empty())
        {
            return need(m_e.boot == "disk", "boot", "must be disk for an image, which has its system already");
        }

        const auto may = Vms::bootsFor(m_e.hypervisor, !m_e.spec);

        if (oneOf(may, m_e.boot))
        {
            return;
        }

        const std::string on =
            m_e.hypervisor == "virtualbox" ? " for a template on virtualbox" : " on " + m_e.hypervisor;
        need(false, "boot", may.size() > 1 ? "must be " + choices(may) : "must be " + may[0] + on);
    }

    const VmEntry& m_e;
    FieldProblems m_out;
};

} // namespace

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
    return oneOf(hypervisors(), std::string(name));
}

std::string Vms::hypervisorList()
{
    return choices(hypervisors());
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

// Hyper-V and Proxmox start an empty VM from the network by themselves (and the boot disk is made on the agent's machine,
// which is not Proxmox's); iPXE does not run on Tart; where a VirtualBox VM's disks are attached is its template's own.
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

    return std::all_of(name.begin(), name.end(),
                       [](char c)
                       {
                           return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
                       });
}

bool Vms::validOtherName(std::string_view name)
{
    return !name.empty() && name.size() <= 200 &&
           std::none_of(name.begin(), name.end(),
                        [](char c)
                        {
                            return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
                        });
}

bool Vms::validSnapshotName(std::string_view name)
{
    return name.size() <= 32 && validName(name);
}

bool Vms::usesSnapshot(VmEntry::Op op)
{
    return op == VmEntry::Op::Snapshot || needsConfirmation(op);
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
            "snapshots work on VMware Fusion and libvirt only"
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

std::string Vms::reason(std::string_view code)
{
    const std::string snapshot = snapshotReason(code);
    return snapshot.empty() ? copyReason(code) : snapshot;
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

    return opName(e.op) + " " + e.name;
}

Json Vms::toJson(const Vms& v)
{
    Json list = Json::Array{};

    for (const VmEntry& e : v.vms)
    {
        Json o;
        o.set("op", opName(e.op)).set("name", e.name);

        if (usesSnapshot(e.op) || !e.snapshot.empty())
        {
            o.set("snapshot", e.snapshot);
        }

        if (e.op == VmEntry::Op::Create)
        {
            o.set("hypervisor", e.hypervisor)
                .set("mac", e.mac)
                .set("network", e.network)
                .set("boot", e.boot)
                .set("start", e.start);

            if (!e.templateName.empty())
            {
                o.set("template", e.templateName);
            }

            if (!e.copyOf.empty())
            {
                o.set("copy_of", e.copyOf);
            }

            if (!e.image.empty())
            {
                o.set("image", e.image);
            }

            if (!e.fromVm.empty())
            {
                o.set("from_vm", e.fromVm);
            }

            if (e.spec)
            {
                o.set("spec", Json()
                                  .set("arch", e.spec->arch)
                                  .set("cpus", e.spec->cpus)
                                  .set("memory_mib", e.spec->memoryMib)
                                  .set("disk_gib", e.spec->diskGib)
                                  .set("guest", e.spec->guest));
            }
        }

        list.push(std::move(o));
    }

    return list;
}

FieldProblems Vms::check(const VmEntry& e)
{
    return EntryCheck(e).run();
}

FieldProblems Vms::check(const Vms& v, std::size_t index)
{
    const VmEntry& e = v.vms[index];
    FieldProblems out = check(e);
    const auto twice = [&](std::string VmEntry::* field)
    {
        return !(e.*field).empty() && std::count_if(v.vms.begin(), v.vms.end(),
                                                    [&](const VmEntry& o)
                                                    {
                                                        return o.*field == e.*field;
                                                    }) > 1;
    };

    if (twice(&VmEntry::name))
    {
        out.push_back({ "name", "is given twice" });
    }

    if (e.op == VmEntry::Op::Create && std::any_of(v.vms.begin(), v.vms.end(),
                                                   [&](const VmEntry& o)
                                                   {
                                                       return &o != &e && o.op == VmEntry::Op::Create &&
                                                              !e.mac.empty() && o.mac == e.mac;
                                                   }))
    {
        out.push_back({ "mac", "gives two machines the MAC " + e.mac });
    }

    return out;
}

bool Vms::read(const Json& list, Vms* out, std::string* why)
{
    if (!list.isArray() || list.array().empty() || list.size() > kMaxVms)
    {
        return refuse(why, "vms must list 1 to 32 virtual machines");
    }

    const auto at = [](std::size_t i)
    {
        return "vms[" + std::to_string(i) + "]";
    };

    Vms v;

    for (std::size_t i = 0; i < list.size(); ++i)
    {
        VmEntry e;

        if (!EntryReader(list[i], at(i)).read(&e, why))
        {
            return false;
        }

        v.vms.push_back(std::move(e));
    }

    for (std::size_t i = 0; i < v.vms.size(); ++i)
    {
        if (const FieldProblems wrong = check(v, i); !wrong.empty())
        {
            return refuse(why, at(i) + "." + wrong[0].field + " " + wrong[0].text);
        }
    }

    *out = std::move(v);
    return true;
}

} // namespace updraft::fleet
