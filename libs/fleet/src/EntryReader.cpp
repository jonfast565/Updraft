#include "EntryReader.h"

#include "updraft/fleet/VmEntry.h"
#include "updraft/fleet/Vms.h"
#include "updraft/fleet/VmSpec.h"

namespace updraft::fleet
{

bool EntryReader::read(VmEntry* out, std::string* why)
{
    if (!m_e.isObject())
    {
        return refuse(why, m_at + " must be an object");
    }

    const auto op = Vms::opFromName(m_e["op"].asString());

    if (!op)
    {
        return refuse(
            why, m_at + ".op must be create, start, stop, shutdown, reset, suspend, resume, delete, snapshot, revert, "
                        "delete-snapshot, adopt, keep or release");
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

    if (out->op == VmEntry::Op::Adopt)
    {
        out->hypervisor = m_e["hypervisor"].asString();
        out->fromVm = m_e["from_vm"].asString();

        return only({ "op", "name", "hypervisor", "from_vm" }, "adopt names the host's VM and what to call it", why);
    }

    if (out->op != VmEntry::Op::Create)
    {
        return only({ "op", "name" }, "the other ops name the VM", why);
    }

    return create(out, why);
}

bool EntryReader::only(const std::vector<std::string>& keys, const char* because, std::string* why) const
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

bool EntryReader::create(VmEntry* out, std::string* why) const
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

VmSpec EntryReader::spec(const base::Json& s)
{
    VmSpec spec;

    if (s.contains("arch"))
    {
        spec.arch = s["arch"].asString();
    }

    if (s.contains("guest"))
    {
        spec.guest = s["guest"].asString();
    }

    number(s, "cpus", &spec.cpus);
    number(s, "memory_mib", &spec.memoryMib);
    number(s, "disk_gib", &spec.diskGib);
    return spec;
}

void EntryReader::number(const base::Json& s, const char* key, int* out)
{
    if (!s.contains(key))
    {
        return;
    }

    const std::int64_t n = s[key].integer().value_or(-1);
    *out = n < 0 || n > 1'000'000'000 ? -1 : int(n);
}

} // namespace updraft::fleet
