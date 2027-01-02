#include "EntryCheck.h"

#include "EntryReader.h"
#include "updraft/fleet/VmEntry.h"
#include "updraft/fleet/Vms.h"
#include "updraft/fleet/VmSpec.h"

namespace updraft::fleet
{

std::string EntryCheck::choices(const std::vector<std::string>& all)
{
    std::string out;

    for (std::size_t i = 0; i < all.size(); ++i)
    {
        out += (i == 0 ? "" : i + 1 == all.size() ? " or " : ", ") + all[i];
    }

    return out;
}

FieldProblems EntryCheck::run()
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

    if (m_e.op == VmEntry::Op::Adopt)
    {
        need(Vms::knownHypervisor(m_e.hypervisor), "hypervisor", "must be " + Vms::hypervisorList());
        otherName();
    }

    return std::move(m_out);
}

void EntryCheck::create()
{
    need(Vms::knownHypervisor(m_e.hypervisor), "hypervisor", "must be " + Vms::hypervisorList());

    if (!m_e.fromVm.empty())
    {
        otherName();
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

void EntryCheck::spec(const VmSpec& s)
{
    need(m_e.templateName.empty(), "template", "cannot go with a spec: a VM needs either a template or a spec");

    // iPXE crashes a VM under Apple's firmware, which has no network boot of its own, so nothing could install an
    // empty one
    need(Vms::installsEmpty(m_e.hypervisor), "template",
         "is missing: it needs a template on " + m_e.hypervisor + ", where an empty VM cannot install itself");

    // QEMU's arm64 machine has no disk Windows can use by itself
    const bool amdOnly = s.guest == "windows" && (m_e.hypervisor == "libvirt" || m_e.hypervisor == "proxmox");

    need(m_e.image.empty() || Vms::validName(m_e.image), "image", "must be an image name the owner listed");
    need(EntryReader::oneOf(Vms::archs(), s.arch), "spec.arch", "must be " + choices(Vms::archs()));
    need(!amdOnly || s.arch != "arm64", "spec.arch",
         "is not possible: windows on " + m_e.hypervisor + " needs arch amd64");
    need(EntryReader::oneOf(Vms::guests(), s.guest), "spec.guest", "must be " + choices(Vms::guests()));
    need(Vms::kCpus.holds(s.cpus), "spec.cpus", "must be " + Vms::kCpus.text());
    size("spec.memory_mib", s.memoryMib, Vms::memoryFor(s.guest), Vms::kMemoryMib);
    size("spec.disk_gib", s.diskGib, Vms::diskFor(s.guest), Vms::kDiskGib);
}

void EntryCheck::boot()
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

    if (EntryReader::oneOf(may, m_e.boot))
    {
        return;
    }

    const std::string on = m_e.hypervisor == "virtualbox" ? " for a template on virtualbox" : " on " + m_e.hypervisor;

    need(false, "boot", may.size() > 1 ? "must be " + choices(may) : "must be " + may[0] + on);
}

} // namespace updraft::fleet
