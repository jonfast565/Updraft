#include "VmWork.h"

#include "../SimpleOp.h"
#include "updraft/vm_hosts/VmSnapshots.h"
#include "VmMaker.h"
#include "VmRecord.h"
#include "VmSourceFinder.h"

#include <algorithm>

namespace updraft::agent
{

using Op = fleet::VmEntry::Op;

namespace
{

const SimpleOp kSimpleOps[] =
{
    {
        Op::Start,
        &vm_hosts::VmHost::start,
        "started",
        "started"
    },
    {
        Op::Stop,
        &vm_hosts::VmHost::stop,
        "stopped",
        "stopped"
    },
    {
        Op::Shutdown,
        &vm_hosts::VmHost::shutDown,
        "shut down",
        "stopped"
    },
    {
        Op::Reset,
        &vm_hosts::VmHost::reset,
        "reset",
        "started"
    },
    {
        Op::Suspend,
        &vm_hosts::VmHost::suspend,
        "suspended",
        "suspended"
    },
    {
        Op::Resume,
        &vm_hosts::VmHost::resume,
        "resumed",
        "resumed"
    },
    {
        Op::Delete,
        &vm_hosts::VmHost::remove,
        "deleted",
        "deleted"
    },
};

}

bool VmWork::knownLastOp(const std::string& op)
{
    const auto matches = [&](const SimpleOp& s)
    {
        return op == s.state && s.op != Op::Delete;
    };

    return op == "created" || op == "reverted" || op == "adopted" ||
           std::any_of(std::begin(kSimpleOps), std::end(kSimpleOps), matches);
}

VmStep VmWork::run(const fleet::Vms& vms, OutputChunker& out)
{
    if (const auto wrong = preflight(vms.vms, out))
    {
        return *wrong;
    }

    VmStep last
    {
        "applied",
        {},
        {}
    };

    for (const fleet::VmEntry& entry : vms.vms)
    {
        if (last.outcome != "applied")
        {
            out.add("out", entry.name + ": skipped\n");
            continue;
        }

        last = runEntry(entry, out);
    }

    return last;
}

VmStep VmWork::runEntry(const fleet::VmEntry& e, OutputChunker& out)
{
    const VmStep step = e.op == Op::Create                        ? make(e, out)
                        : e.op == Op::Adopt                       ? adopt(e, out)
                        : e.op == Op::Keep || e.op == Op::Release ? hold(e, out)
                        : fleet::Vms::usesSnapshot(e.op)          ? snapshotOp(e, out)
                                                                  : simpleOp(e, out);

    if (step.outcome != "applied")
    {
        out.add("err", e.name + ": " + step.code + (step.detail.empty() ? "" : ": " + step.detail) + "\n");
    }

    return step;
}

std::optional<VmStep> VmWork::preflight(const std::vector<fleet::VmEntry>& entries, OutputChunker& out)
{
    for (const fleet::VmEntry& e : entries)
    {
        if (!fleet::Vms::usesSnapshot(e.op))
        {
            continue;
        }

        const OwnedVm* known = VmRecord::find(m_view, e.name);
        vm_hosts::VmHost* host = known ? m_ground.host(known->hypervisor) : nullptr;

        if (!host)
        {
            return VmStep
            {
                "failed",
                "not-ours",
                e.name + " was not created by this agent"
            };
        }

        const vm_hosts::VmSnapshots::Step step =
            vm_hosts::VmSnapshots(*host, m_options.config, known->id, known->snapshots).check(e);

        if (step.code.empty())
        {
            continue;
        }

        out.add("err", e.name + ": " + step.code + ": " + step.detail + "\n");

        if (entries.size() > 1)
        {
            out.add("out", "nothing in this command was done\n");
        }

        return VmStep
        {
            "failed",
            step.code,
            step.detail
        };
    }

    return std::nullopt;
}

// The list, and for a revert the last action, are put down as not known first, so an agent cut off half way does not
// come back claiming to know them.
VmStep VmWork::snapshotOp(const fleet::VmEntry& e, OutputChunker& out)
{
    const OwnedVm* owned = VmRecord::find(m_view, e.name);
    vm_hosts::VmHost* host = owned ? m_ground.host(owned->hypervisor) : nullptr;

    if (!host)
    {
        return { "failed", "not-ours", e.name + " was not created by this agent" };
    }

    OwnedVm vm = *owned;
    const std::string lastOp = vm.lastOp;
    const auto known = vm.snapshots;

    vm.snapshots.reset();

    if (e.op == Op::Revert)
    {
        vm.lastOp.clear();
    }

    record(vm, true);

    const vm_hosts::VmSnapshots::Step step = vm_hosts::VmSnapshots(*host, m_options.config, vm.id, known).run(e);

    vm.snapshots = step.list;

    const bool untouched = !step.code.empty() && step.code != "tool"; // a check said no

    if (untouched)
    {
        vm.snapshots = step.list ? step.list : known;
    }

    vm.lastOp = e.op != Op::Revert || untouched ? lastOp
                : step.code.empty()             ? "reverted"
                : step.stopped                  ? "stopped"
                                                : "";
    record(vm, true);

    if (!step.code.empty())
    {
        return { "failed", step.code, step.detail };
    }

    out.add("out", e.name + ": " + step.said + "\n");
    return { "applied", {}, {} };
}

VmStep VmWork::simpleOp(const fleet::VmEntry& e, OutputChunker& out)
{
    const OwnedVm* known = VmRecord::find(m_view, e.name);

    if (!known)
    {
        return { "failed", "not-ours", e.name + " was not created by this agent" };
    }

    if (e.op == Op::Delete && known->permanent)
    {
        return { "failed", "permanent", fleet::Vms::reason("permanent") };
    }

    vm_hosts::VmHost* host = m_ground.host(known->hypervisor);

    if (!host)
    {
        return { "failed", "hypervisor-off", known->hypervisor + " is not available here" };
    }

    const auto isAsked = [&](const SimpleOp& s)
    {
        return s.op == e.op;
    };

    const auto op = std::find_if(std::begin(kSimpleOps), std::end(kSimpleOps), isAsked);

    if (op == std::end(kSimpleOps))
    {
        return { "failed", "op", "not an op on an existing VM" };
    }

    if (const std::string why = (host->*op->call)(known->id); !why.empty())
    {
        return { "failed", "tool", why };
    }

    if (e.op == Op::Shutdown && !wentOff(*host, known->id))
    {
        return { "failed", "still-on", "it was asked to shut down and still runs" };
    }

    out.add("out", e.name + ": " + op->done + "\n");

    OwnedVm vm = *known;
    vm.lastOp = op->state;

    record(vm, e.op != Op::Delete);
    return { "applied", {}, {} };
}

// Nothing is changed on the host: the agent only knows the VM from now on, by what tells it from every other.
VmStep VmWork::adopt(const fleet::VmEntry& e, OutputChunker& out)
{
    vm_hosts::VmHost* host = m_ground.host(e.hypervisor);

    if (!host)
    {
        return { "failed", "hypervisor-off", e.hypervisor + " is not available here" };
    }

    vm_hosts::VmOther other;

    if (const auto wrong = VmSourceFinder::named(*host, e.fromVm, "no-such-vm", &other))
    {
        return *wrong;
    }

    std::string why;

    OwnedVm vm;
    vm.name = e.name;
    vm.hypervisor = e.hypervisor;
    vm.id = host->adopt(other, &why);
    vm.lastOp = "adopted";
    vm.permanent = vm.adopted = true;

    if (vm.id.empty())
    {
        return VmSourceFinder::about(e.fromVm, "tool", why);
    }

    const auto isIt = [&](const OwnedVm& v)
    {
        return v.hypervisor == vm.hypervisor && v.id == vm.id;
    };

    if (const auto known = std::ranges::find_if(m_view, isIt); known != m_view.end())
    {
        return VmSourceFinder::about(e.fromVm, "adopted-already", "the agent manages it already, as " + known->name);
    }

    record(vm, true);
    out.add("out", e.name + ": taken over (“" + e.fromVm + "”)\n");

    return { "applied", {}, {} };
}

VmStep VmWork::hold(const fleet::VmEntry& e, OutputChunker& out)
{
    const OwnedVm* known = VmRecord::find(m_view, e.name);

    if (!known)
    {
        return { "failed", "not-ours", e.name + " was not created by this agent" };
    }

    OwnedVm vm = *known;
    vm.permanent = e.op == Op::Keep;

    record(vm, vm.permanent || !vm.adopted);
    out.add("out", e.name + (vm.permanent ? ": permanent\n"
                             : vm.adopted ? ": left to its owner\n"
                                          : ": not permanent\n"));

    return { "applied", {}, {} };
}

// The system in it takes its time, and may ask somebody first.
bool VmWork::wentOff(vm_hosts::VmHost& host, const std::string& id) const
{
    for (int waited = 0; waited < m_options.shutdownSeconds && !(m_options.leave && m_options.leave()); ++waited)
    {
        if (host.power(id) == vm_hosts::VmPower::Stopped)
        {
            return true;
        }

        vm_hosts::VmHost::sleep(1000);
    }

    return host.power(id) == vm_hosts::VmPower::Stopped;
}

VmStep VmWork::make(const fleet::VmEntry& e, OutputChunker& out)
{
    const auto keep = [this](const OwnedVm& vm, bool add)
    {
        record(vm, add);
    };

    return VmMaker(m_options, m_boot, m_view, keep).create(e, out);
}

// The view here and the engine's record are kept the same.
void VmWork::record(const OwnedVm& vm, bool add)
{
    VmRecord::put(&m_view, vm, add);
    m_record(vm, add);
}

} // namespace updraft::agent
