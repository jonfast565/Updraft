#include "VmSourceFinder.h"

#include "updraft/base/Text.h"
#include "updraft/vm_hosts/VmSnapshots.h"
#include "VmRecord.h"

#include <algorithm>

namespace updraft::agent
{

// Right before the copy, since an entry before this one may have stopped it. What a hypervisor cannot tell about sizes
// does not stop a copy; not knowing whether the VM is off does.
std::optional<VmStep> VmSourceFinder::problem(vm_hosts::VmHost& host, const OwnedVm& source) const
{
    vm_hosts::VmPower power = host.power(source.id);

    if (host.savedLooksStopped() && power == vm_hosts::VmPower::Stopped && source.lastOp == "suspended")
    {
        power = vm_hosts::VmPower::Suspended;
    }

    return power == vm_hosts::VmPower::Stopped ? problem(power, host.source(source.id)) : problem(power, {});
}

std::optional<VmStep> VmSourceFinder::problem(vm_hosts::VmPower power, const vm_hosts::VmSource& size) const
{
    if (power == vm_hosts::VmPower::Unknown)
    {
        return VmStep
        {
            "failed",
            "source-state",
            fleet::Vms::copyReason("source-state")
        };
    }

    if (power != vm_hosts::VmPower::Stopped)
    {
        return VmStep
        {
            "failed",
            "source-on",
            "it is " + vm_hosts::VmSnapshots::powerText(power) + ": shut it down first"
        };
    }

    if (size.diskBytes > std::int64_t(m_options.config.maxDiskGib) * 1024 * 1024 * 1024)
    {
        return VmStep
        {
            "failed",
            "source-disk",
            "its disk has " + base::Text::bytesIec(double(size.diskBytes)) + " and the owner allows " +
                std::to_string(m_options.config.maxDiskGib) + " GiB"
        };
    }

    if (size.copyBytes < 0 || size.freeBytes < 0 ||
        size.copyBytes + vm_hosts::VmSnapshots::kReserveBytes <= size.freeBytes)
    {
        return std::nullopt;
    }

    return VmStep
    {
        "failed",
        "disk-space",
        "the copy needs " +
            base::Text::bytesIec(double(size.copyBytes + vm_hosts::VmSnapshots::kReserveBytes)) +
            " and there is " + base::Text::bytesIec(double(size.freeBytes)) + " free"
    };
}

// The hypervisor's own list is asked each time, right before it is needed: names are not the agent's to keep.
std::optional<VmStep> VmSourceFinder::named(vm_hosts::VmHost& host, const std::string& name, const std::string& none,
                                            vm_hosts::VmOther* out)
{
    std::string why;
    auto all = host.others(&why);

    if (!all)
    {
        return about(name, "tool", why);
    }

    const auto isAnother = [&](const vm_hosts::VmOther& o)
    {
        return o.name != name;
    };

    std::erase_if(*all, isAnother);

    if (all->size() != 1)
    {
        return about(name, all->empty() ? none : "source-ambiguous");
    }

    *out = all->front();

    return std::nullopt;
}

VmStep VmSourceFinder::about(const std::string& name, const std::string& code, const std::string& detail)
{
    return { "failed", code, "“" + name + "”: " + (detail.empty() ? fleet::Vms::reason(code) : detail) };
}

std::optional<VmStep> VmSourceFinder::other(vm_hosts::VmHost& host, const fleet::VmEntry& e,
                                            vm_hosts::VmCreate* c) const
{
    vm_hosts::VmOther vm;

    if (const auto wrong = named(host, e.fromVm, "no-source", &vm))
    {
        return wrong;
    }

    c->templateRef = vm.templateRef;
    c->sourceId = vm.sourceId;

    const std::string id = vm.sourceId.empty() ? vm.templateRef : vm.sourceId;
    const vm_hosts::VmPower power = vm.power == vm_hosts::VmPower::Unknown ? host.power(id) : vm.power;
    const auto wrong = problem(power, vm.size.diskBytes < 0 ? host.source(id) : vm.size);

    return wrong ? std::optional(about(e.fromVm, wrong->code, wrong->detail)) : std::nullopt;
}

std::optional<VmStep> VmSourceFinder::find(vm_hosts::VmHost& host, const fleet::VmEntry& entry,
                                           vm_hosts::VmCreate* order, bool* seeded) const
{
    if (!entry.fromVm.empty())
    {
        return other(host, entry, order);
    }

    if (entry.copyOf.empty())
    {
        return std::nullopt;
    }

    const OwnedVm* source = VmRecord::find(m_view, entry.copyOf);

    if (!source || source->hypervisor != entry.hypervisor)
    {
        return VmStep
        {
            "failed",
            "no-source",
            fleet::Vms::copyReason("no-source")
        };
    }

    order->sourceId = source->id;
    order->sourceHasBootDisk = source->bootDisk;

    *seeded = source->seeded;
    auto wrong = problem(host, *source);

    if (wrong)
    {
        wrong->detail = entry.copyOf + ": " + wrong->detail;
    }

    return wrong;
}

} // namespace updraft::agent
