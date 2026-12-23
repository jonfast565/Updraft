#include "updraft/fleet/Vms.h"

#include <algorithm>
#include <map>
#include <set>

namespace updraft::fleet {

using base::Json;

namespace {

struct OpName { VmEntry::Op op; const char *name; };
const OpName kOps[] = {{VmEntry::Op::Create, "create"}, {VmEntry::Op::Start, "start"}, {VmEntry::Op::Stop, "stop"},
                       {VmEntry::Op::Suspend, "suspend"}, {VmEntry::Op::Resume, "resume"}, {VmEntry::Op::Delete, "delete"},
                       {VmEntry::Op::Snapshot, "snapshot"}, {VmEntry::Op::Revert, "revert"}, {VmEntry::Op::DeleteSnapshot, "delete-snapshot"}};

const std::vector<std::string> kArchs = {"arm64", "amd64"}, kGuests = {"debian", "ubuntu", "rhel", "windows", "other"},
                               kBoots = {"ipxe-disk", "disk"};

bool reject(std::string *why, const std::string &msg) { if (why) *why = msg; return false; }
bool oneOf(const std::vector<std::string> &list, const std::string &s) { return std::find(list.begin(), list.end(), s) != list.end(); }
bool hex(char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }
int hexValue(char c) { return c <= '9' ? c - '0' : c - 'a' + 10; }

// A whole number in [lo, hi] from `o[key]`, or `def` when absent.
bool whole(const Json &o, const char *key, int lo, int hi, int def, int *out)
{
    if (!o.contains(key)) {
        *out = def;
        return true;
    }
    const auto n = o[key].integer();
    if (!n || *n < lo || *n > hi) return false;
    *out = int(*n);
    return true;
}

// The parse of one entry; names its place in every reason.
class EntryReader {
public:
    EntryReader(const Json &e, std::size_t index) : m_e(e), m_at("vms[" + std::to_string(index) + "]") {}

    bool read(VmEntry *out, std::string *why)
    {
        if (!m_e.isObject()) return reject(why, m_at + " must be an object");
        const auto op = Vms::opFromName(m_e["op"].asString());
        if (!op) return reject(why, m_at + ".op must be create, start, stop, suspend, resume, delete, snapshot, revert or delete-snapshot");
        out->op = *op;
        out->name = m_e["name"].asString();
        if (!m_e["name"].isString() || !Vms::validName(out->name)) return reject(why, m_at + ".name must be 1-40 lower-case letters, digits and -, starting with a letter");
        if (Vms::usesSnapshot(out->op)) return snapshot(out, why);
        if (m_e.contains("snapshot")) return reject(why, m_at + ": snapshot is only for snapshot, revert and delete-snapshot");
        if (out->op != VmEntry::Op::Create) return onlyName(why);
        return create(out, why);
    }

private:
    bool onlyName(std::string *why) const
    {
        for (const auto &[key, v] : m_e.object())
            if (key != "op" && key != "name") return reject(why, m_at + ": " + key + " is only for create (the other ops name the VM)");
        return true;
    }
    bool snapshot(VmEntry *out, std::string *why) const
    {
        for (const auto &[key, v] : m_e.object())
            if (key != "op" && key != "name" && key != "snapshot") return reject(why, m_at + ": " + key + " is only for create (the snapshot ops name the VM and the snapshot)");
        out->snapshot = m_e["snapshot"].asString();
        return (m_e["snapshot"].isString() && Vms::validSnapshotName(out->snapshot)) ||
               reject(why, m_at + ".snapshot must be 1-32 lower-case letters, digits and -, starting with a letter");
    }
    bool create(VmEntry *out, std::string *why) const
    {
        out->hypervisor = m_e["hypervisor"].asString();
        if (!Vms::knownHypervisor(out->hypervisor)) return reject(why, m_at + ".hypervisor must be " + Vms::hypervisorList());
        out->templateName = m_e["template"].asString();
        if (m_e.contains("template") == m_e.contains("spec")) return reject(why, m_at + " needs either a template or a spec");
        if (m_e.contains("template") && !Vms::validName(out->templateName)) return reject(why, m_at + ".template must be a template name the owner listed");
        if (m_e.contains("spec") && !spec(m_e["spec"], out, why)) return false;
        if (out->hypervisor == "libvirt" && out->spec && out->spec->guest == "windows" && out->spec->arch != "amd64")   // QEMU's arm64 machine has no disk Windows can use by itself
            return reject(why, m_at + ".spec: windows on libvirt needs arch amd64");
        if (out->hypervisor == "hyperv" && m_e["boot"].asString() != "disk") return reject(why, m_at + ".boot must be disk on hyperv (it starts from the network by itself)");
        // iPXE crashes a VM under Apple's firmware, which has no network boot of its own, so nothing could install an empty one
        if (out->hypervisor == "tart" && out->spec) return reject(why, m_at + " needs a template on tart: an empty VM cannot install itself there");
        if (out->hypervisor == "tart" && m_e["boot"].asString() != "disk") return reject(why, m_at + ".boot must be disk on tart (iPXE does not run there)");
        if (out->hypervisor == "virtualbox" && !out->spec && m_e["boot"].asString() != "disk")   // where its disks are attached is the template's own
            return reject(why, m_at + ".boot must be disk for a template on virtualbox");
        // the boot disk is made on the agent's machine, and Proxmox is another one
        if (out->hypervisor == "proxmox" && m_e["boot"].asString() != "disk") return reject(why, m_at + ".boot must be disk on proxmox (an empty VM starts from the network by itself)");
        if (out->hypervisor == "proxmox" && out->spec && out->spec->guest == "windows" && out->spec->arch != "amd64") return reject(why, m_at + ".spec: windows on proxmox needs arch amd64");
        out->mac = m_e["mac"].asString();
        if (!Vms::validMac(out->hypervisor, out->mac))
            return reject(why, m_at + ".mac must be a lower-case unicast MAC" + std::string(out->hypervisor == "fusion" ? " from 00:50:56:00:00:00 to 00:50:56:3f:ff:ff" : ""));
        out->network = m_e["network"].asString();
        if (!Vms::validName(out->network)) return reject(why, m_at + ".network must name one of the owner's networks");
        out->boot = m_e.contains("boot") ? m_e["boot"].asString() : out->boot;
        if (!oneOf(kBoots, out->boot)) return reject(why, m_at + ".boot must be ipxe-disk or disk");
        if (m_e.contains("start") && !m_e["start"].isBool()) return reject(why, m_at + ".start must be true or false");
        out->start = m_e["start"].asBool(true);
        return true;
    }
    bool spec(const Json &s, VmEntry *out, std::string *why) const
    {
        if (!s.isObject()) return reject(why, m_at + ".spec must be an object");
        VmSpec v;
        v.arch = s.contains("arch") ? s["arch"].asString() : v.arch;
        v.guest = s.contains("guest") ? s["guest"].asString() : v.guest;
        if (!oneOf(kArchs, v.arch)) return reject(why, m_at + ".spec.arch must be arm64 or amd64");
        if (!oneOf(kGuests, v.guest)) return reject(why, m_at + ".spec.guest must be debian, ubuntu, rhel, windows or other");
        if (!whole(s, "cpus", 1, 16, v.cpus, &v.cpus)) return reject(why, m_at + ".spec.cpus must be 1 to 16");
        if (!whole(s, "memory_mib", 512, 65536, v.memoryMib, &v.memoryMib)) return reject(why, m_at + ".spec.memory_mib must be 512 to 65536");
        if (!whole(s, "disk_gib", 4, 2048, v.diskGib, &v.diskGib)) return reject(why, m_at + ".spec.disk_gib must be 4 to 2048");
        if (v.guest == "windows" && (v.memoryMib < 4096 || v.diskGib < 64))   // Windows 11's own minimums
            return reject(why, m_at + ".spec: windows needs memory_mib 4096 and disk_gib 64 at least");
        out->spec = v;
        return true;
    }

    const Json &m_e;
    std::string m_at;
};

} // namespace

const std::vector<std::string> &Vms::hypervisors()
{
    static const std::vector<std::string> all{"fusion", "utm", "libvirt", "hyperv", "tart", "virtualbox", "proxmox"};
    return all;
}

bool Vms::knownHypervisor(std::string_view name) { return oneOf(hypervisors(), std::string(name)); }

std::string Vms::hypervisorList()
{
    const auto &all = hypervisors();
    std::string out;
    for (std::size_t i = 0; i < all.size(); ++i) out += (i == 0 ? "" : i + 1 == all.size() ? " or " : ", ") + all[i];
    return out;
}

bool Vms::hostArchOnly(std::string_view hypervisor) { return hypervisor == "hyperv" || hypervisor == "tart" || hypervisor == "virtualbox"; }

bool Vms::overNetwork(std::string_view hypervisor) { return hypervisor == "proxmox"; }

bool Vms::validName(std::string_view name)
{
    if (name.empty() || name.size() > 40 || !(name.front() >= 'a' && name.front() <= 'z') || name.back() == '-') return false;
    return std::all_of(name.begin(), name.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; });
}

bool Vms::validSnapshotName(std::string_view name) { return name.size() <= 32 && validName(name); }

bool Vms::usesSnapshot(VmEntry::Op op) { return op == VmEntry::Op::Snapshot || needsConfirmation(op); }

bool Vms::needsConfirmation(VmEntry::Op op) { return op == VmEntry::Op::Revert || op == VmEntry::Op::DeleteSnapshot; }

std::string Vms::warning(const VmEntry &e)
{
    if (e.op == VmEntry::Op::DeleteSnapshot)
        return "Deleting the snapshot " + e.snapshot + " of " + e.name + " cannot be undone: the VM keeps its present state, but can no longer go back to that one.";
    if (e.op != VmEntry::Op::Revert) return {};
    return "Everything that happened in " + e.name + " since the snapshot " + e.snapshot + " was taken is lost for good. If the VM is running it is powered off first, "
           "without shutting down. Commands it already ran and that are still valid may run in it again, because its agent goes back in time too.";
}

std::string Vms::snapshotReason(std::string_view code)
{
    static const std::map<std::string_view, const char *> reasons{
        {"snapshots-unsupported", "snapshots work on VMware Fusion and libvirt only"},
        {"snapshots-off", "the machine's owner turned snapshots off (vms.max_snapshots is 0)"},
        {"snapshot-limit", "the owner's limit on snapshots, or on the space they and the VM may use, is reached; delete one first"},
        {"snapshot-exists", "the VM already has a snapshot of that name"},
        {"no-snapshot", "the VM has no snapshot of that name"},
        {"snapshot-ambiguous", "the VM has more than one snapshot of that name"},
        {"vm-running", "the VM is running: stop or suspend it first"},
        {"vm-state", "the hypervisor did not say clearly what state the VM or its snapshots are in, so nothing was changed"},
        {"disk-space", "too little free disk space on the VM host"},
    };
    const auto it = reasons.find(code);
    return it == reasons.end() ? std::string() : it->second;
}

bool Vms::validMac(std::string_view hypervisor, std::string_view mac)
{
    if (mac.size() != 17) return false;
    for (std::size_t i = 0; i < 17; ++i)
        if (i % 3 == 2 ? mac[i] != ':' : !hex(mac[i])) return false;
    if (hexValue(mac[1]) & 1) return false;   // multicast
    if (mac == "00:00:00:00:00:00") return false;
    // Fusion takes a static MAC only from its own range: 00:50:56, then a fourth byte up to 3f
    return hypervisor != "fusion" || (mac.substr(0, 9) == "00:50:56:" && hexValue(mac[9]) <= 3);
}

std::string Vms::opName(VmEntry::Op op)
{
    for (const auto &o : kOps)
        if (o.op == op) return o.name;
    return {};
}

std::optional<VmEntry::Op> Vms::opFromName(std::string_view name)
{
    for (const auto &o : kOps)
        if (name == o.name) return o.op;
    return std::nullopt;
}

std::string Vms::describe(const VmEntry &e)
{
    if (e.op == VmEntry::Op::Snapshot) return "snapshot " + e.name + " as " + e.snapshot;
    if (e.op == VmEntry::Op::Revert) return "revert " + e.name + " to " + e.snapshot;
    if (e.op == VmEntry::Op::DeleteSnapshot) return "delete-snapshot " + e.snapshot + " of " + e.name;
    return opName(e.op) + " " + e.name;
}

Json Vms::toJson(const Vms &v)
{
    Json list = Json::Array{};
    for (const VmEntry &e : v.vms) {
        Json o;
        o.set("op", opName(e.op)).set("name", e.name);
        if (usesSnapshot(e.op) || !e.snapshot.empty()) o.set("snapshot", e.snapshot);
        if (e.op == VmEntry::Op::Create) {
            o.set("hypervisor", e.hypervisor).set("mac", e.mac).set("network", e.network).set("boot", e.boot).set("start", e.start);
            if (!e.templateName.empty()) o.set("template", e.templateName);
            if (e.spec) o.set("spec", Json().set("arch", e.spec->arch).set("cpus", e.spec->cpus).set("memory_mib", e.spec->memoryMib)
                                        .set("disk_gib", e.spec->diskGib).set("guest", e.spec->guest));
        }
        list.push(std::move(o));
    }
    return list;
}

bool Vms::read(const Json &list, Vms *out, std::string *why)
{
    if (!list.isArray() || list.array().empty() || list.size() > kMaxVms) return reject(why, "vms must list 1 to 32 virtual machines");
    Vms v;
    std::set<std::string> names, macs;
    for (std::size_t i = 0; i < list.size(); ++i) {
        VmEntry e;
        if (!EntryReader(list[i], i).read(&e, why)) return false;
        if (!names.insert(e.name).second) return reject(why, "vms names " + e.name + " twice");
        if (!e.mac.empty() && !macs.insert(e.mac).second) return reject(why, "vms gives two machines the MAC " + e.mac);
        v.vms.push_back(std::move(e));
    }
    *out = std::move(v);
    return true;
}

} // namespace updraft::fleet
