#include "VmPush.h"

#include "Confirmation.h"
#include "fleet/OutputFollower.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/VmsFile.h"

#include <string>
#include <utility>

bool VmPush::read()
{
    std::string why;

    if (!m_p.isSet("vms") && m_p.isSet("op"))
    {
        return readOp();
    }

    if (!m_p.isSet("vms"))
    {
        return wrong("vm needs --vms FILE (updraftctl fleet vm example --dir D)");
    }

    if (updraft::fleet::VmsFile::read(m_p.value("vms"), &m_vms, &why))
    {
        return true;
    }

    return wrong("--vms: " + why);
}

updraft::fleet::BuiltCommand VmPush::build(const Frame& frame) const
{
    return updraft::fleet::CommandBuilder::buildVms(m_vms, frame.target, frame.now, frame.last, frame.minutes);
}

bool VmPush::readCopy()
{
    using updraft::fleet::Vms;

    if (m_p.values("vm").size() != 1 || m_p.values("as").empty() || !m_p.isSet("hypervisor") || !m_p.isSet("network"))
    {
        return wrong("--op copy needs one --vm NAME, --as NEW (repeatable), --hypervisor " + Vms::hypervisorList() +
                     " and --network NAME");
    }

    std::string why;

    m_vms = Vms::copies(m_p.value("vm"), m_p.value("hypervisor"), m_p.values("as"), m_p.value("network"),
                        !m_p.isSet("no-start"));

    if (Vms::read(Vms::toJson(m_vms), &m_vms, &why))
    {
        return true;
    }

    return wrong(why);
}

// One VM of the host: --vm is its name there, --as what it is called from now on.
bool VmPush::readAdopt()
{
    using updraft::fleet::Vms;

    if (m_p.values("vm").size() != 1 || m_p.values("as").size() != 1 || !m_p.isSet("hypervisor"))
    {
        return wrong(
            "--op adopt needs one --vm NAME as the hypervisor shows it, one --as NEW and --hypervisor proxmox");
    }

    updraft::fleet::VmEntry entry;
    entry.op = updraft::fleet::VmEntry::Op::Adopt;
    entry.name = m_p.value("as");
    entry.hypervisor = m_p.value("hypervisor");
    entry.fromVm = m_p.value("vm");

    m_vms.vms.push_back(std::move(entry));

    std::string why;

    return Vms::read(Vms::toJson(m_vms), &m_vms, &why) || wrong(why);
}

bool VmPush::readOp()
{
    using updraft::fleet::VmEntry;
    using updraft::fleet::Vms;

    if (m_p.value("op") == "copy")
    {
        return readCopy();
    }

    if (m_p.value("op") == "adopt")
    {
        return readAdopt();
    }

    const auto op = Vms::opFromName(m_p.value("op"));

    if (!op || *op == VmEntry::Op::Create || m_p.values("vm").empty())
    {
        return wrong(
            "vm needs --vms FILE, or --op adopt|copy|start|shutdown|stop|reset|suspend|resume|keep|release|delete|snapshot|revert|delete-snapshot and --vm NAME, or --op pause-pool|resume-pool and --vm POOL");
    }

    if (Vms::usesSnapshot(*op) != m_p.isSet("snapshot"))
    {
        return wrong("--snapshot NAME goes with --op snapshot, revert and delete-snapshot, and only those");
    }

    for (const std::string& name : m_p.values("vm"))
    {
        VmEntry entry;
        entry.op = *op;
        entry.name = name;
        entry.snapshot = m_p.value("snapshot");

        m_vms.vms.push_back(std::move(entry));
    }

    std::string why;

    if (Vms::read(Vms::toJson(m_vms), &m_vms, &why))
    {
        return true; // before a question is asked about it
    }

    return wrong(why);
}

bool VmPush::confirmed() const
{
    return Confirmation::given(m_vms, m_p.values("confirm"));
}

int VmPush::minutes() const
{
    return Confirmation::needed(m_vms) ? OutputFollower::kGuardedMinutes : PushAction::minutes();
}
