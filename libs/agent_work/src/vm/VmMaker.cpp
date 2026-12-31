#include "VmMaker.h"

#include "updraft/base/Fs.h"
#include "updraft/vm_hosts/BootDisk.h"
#include "updraft/vm_hosts/DiskImage.h"
#include "updraft/vm_hosts/VmSnapshots.h"
#include "VmSourceFinder.h"

namespace updraft::agent
{

// Made, its MAC read back (a hypervisor that picked another one fails the entry, the VM kept so it can be deleted),
// then started when asked. The boot disk is written for this VM and removed once the hypervisor has its copy.
VmStep VmMaker::create(const fleet::VmEntry& entry, OutputChunker& out)
{
    vm_hosts::VmHost* host = m_ground.host(entry.hypervisor);

    if (!host)
    {
        return { "failed", "hypervisor-off", entry.hypervisor + " is not available here" };
    }

    vm_hosts::VmCreate order
    {
        entry,
        m_options.config.dir,
        entry.templateName.empty() ? std::string()
                                   : m_options.config.templates.at(entry.templateName),
        {},
        m_options.config.networks.at(entry.network)
    };

    const bool copy = !entry.copyOf.empty() || !entry.fromVm.empty();
    bool seeded = !entry.image.empty() && !m_options.config.images.at(entry.image).seed.empty();

    if (const auto wrong = VmSourceFinder(m_options, m_view).find(*host, entry, &order, &seeded))
    {
        return *wrong;
    }

    base::Fs::makeDirs(order.dir);

    if (const auto wrong = writeBootDisk(entry, copy && seeded, &order))
    {
        base::Fs::remove(order.bootDisk); // half written, perhaps
        return *wrong;
    }

    const auto noImage = entry.image.empty() ? std::nullopt : fromImage(*host, entry, &order);
    const vm_hosts::VmCreated made =
        noImage ? vm_hosts::VmCreated{ {}, {}, noImage->code, noImage->detail } : host->create(order);

    for (const std::string& file : { order.bootDisk, order.disk })
    {
        if (!file.empty())
        {
            base::Fs::remove(file); // what the host did not take
        }
    }

    VmStep failed = judged(entry, made);

    if (copy && !failed.code.empty() && !made.unfinished)
    {
        discard(*host, made.id, &failed, entry);
        return failed;
    }

    const OwnedVm vm
    {
        entry.name,
        entry.hypervisor,
        made.id,
        "created",
        vm_hosts::VmSnapshotList{},
        !order.bootDisk.empty(),
        seeded
    };

    if (!made.id.empty())
    {
        m_record(vm, true);
    }

    if (!failed.code.empty())
    {
        return failed;
    }

    out.add("out", createdText(entry, vm));
    return entry.start ? startNew(*host, vm, out) : VmStep{ "applied", {}, {} };
}

// The new VM's disk, from an image the owner listed, and the seed disk beside it.
std::optional<VmStep> VmMaker::fromImage(const vm_hosts::VmHost& host, const fleet::VmEntry& e,
                                         vm_hosts::VmCreate* c) const
{
    const vm_hosts::VmSettings::Image& image = m_options.config.images.at(e.image);

    if (host.diskFormat().empty())
    {
        c->image = host.imageOf(image);
        return std::nullopt;
    }

    const std::string base = base::Fs::utf8(base::Fs::path(c->dir) / e.name);

    if (!image.seed.empty())
    {
        c->bootDisk = base + "-seed.img";

        if (const std::string why = vm_hosts::BootDisk::writeSeed(c->bootDisk, e.name, image.seed); !why.empty())
        {
            return VmStep
            {
                "failed",
                "image-seed",
                why
            };
        }
    }

    c->disk = base + "-disk." + host.diskFormat();

    const auto exec = m_options.imageTool
                          ? m_options.imageTool
                          : vm_hosts::VmHost::processExec(vm_hosts::VmHost::kSnapshotTimeoutMs, {}, true);
    const auto written = vm_hosts::DiskImage(m_options.config.qemuImg, exec)
                             .write(image.file, image.format, c->disk, host.diskFormat(), e.spec->diskGib);

    return written.code.empty() ? std::nullopt
                                : std::optional(VmStep
                                {
                                    "failed",
                                    written.code,
                                    e.image + ": " + written.detail
                                });
}

std::optional<VmStep> VmMaker::writeBootDisk(const fleet::VmEntry& entry, bool seededCopy,
                                             vm_hosts::VmCreate* order) const
{
    if (entry.boot == "ipxe-disk")
    {
        const std::string arch = VmGround::archOf(entry);
        const auto archEnum = arch == "arm64" ? fleet::BootProfile::Arch::Arm64 : fleet::BootProfile::Arch::Amd64;

        order->bootDisk = base::Fs::utf8(base::Fs::path(order->dir) / (entry.name + "-boot.img"));

        if (const std::string why =
                vm_hosts::BootDisk::write(order->bootDisk, archEnum, m_boot.ipxeFor.at(arch), m_boot.url);
            !why.empty())
        {
            return VmStep
            {
                "failed",
                "boot",
                why
            };
        }
    }

    if (seededCopy)
    {
        order->bootDisk = base::Fs::utf8(base::Fs::path(order->dir) / (entry.name + "-seed.img"));

        if (const std::string why = vm_hosts::BootDisk::writeSeed(order->bootDisk, entry.name, {}); !why.empty())
        {
            return VmStep
            {
                "failed",
                "image-seed",
                why
            };
        }
    }

    return std::nullopt;
}

VmStep VmMaker::judged(const fleet::VmEntry& entry, const vm_hosts::VmCreated& made)
{
    if (made.code.empty() && made.mac != entry.mac)
    {
        return
        {
            "failed", "mac",
            entry.hypervisor + " gave it " + (made.mac.empty() ? std::string("no MAC") : made.mac) + ", not " +
                entry.mac
        };
    }

    return { "failed", made.code, made.error };
}

std::string VmMaker::createdText(const fleet::VmEntry& entry, const OwnedVm& vm)
{
    const bool copy = !entry.copyOf.empty() || !entry.fromVm.empty();
    const std::string what = entry.spec ? VmGround::archOf(entry) + ", " + std::to_string(entry.spec->cpus) +
                                              " CPUs, " + std::to_string(entry.spec->memoryMib) + " MiB, " +
                                              std::to_string(entry.spec->diskGib) + " GiB" +
                                              (entry.image.empty() ? "" : ", from " + entry.image)
                             : copy     ? "copy of " + entry.copyOf + entry.fromVm
                                        : "from " + entry.templateName;

    return entry.name + ": created on " + entry.hypervisor + " (" + what + "), " + entry.mac + " on " + entry.network +
           (!vm.bootDisk ? ""
            : !vm.seeded ? ", iPXE boot disk"
                         : ", with a seed disk") +
           "\n";
}

VmStep VmMaker::startNew(vm_hosts::VmHost& host, OwnedVm vm, OutputChunker& out)
{
    if (const std::string why = host.start(vm.id); !why.empty())
    {
        return { "failed", "tool", why };
    }

    vm.lastOp = "started";
    m_record(vm, true);
    out.add("out", vm.name + ": started\n");
    return { "applied", {}, {} };
}

// Nothing is left of a copy that failed, unless it cannot be deleted either: then it stays the agent's own.
void VmMaker::discard(vm_hosts::VmHost& host, const std::string& id, VmStep* failed, const fleet::VmEntry& e)
{
    if (id.empty())
    {
        return;
    }

    const std::string why = host.remove(id);

    if (why.empty())
    {
        return;
    }

    m_record({ e.name, e.hypervisor, id, "created", vm_hosts::VmSnapshotList{} }, true);
    failed->detail += "; what was copied is still there: " + why;
}

} // namespace updraft::agent
