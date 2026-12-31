#include "updraft/agent/VmRunner.h"

#include "SimpleOp.h"
#include "updraft/agent/OwnedVm.h"
#include "updraft/base/Arch.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Text.h"
#include "updraft/vm_hosts/BootDisk.h"
#include "updraft/vm_hosts/DiskImage.h"
#include "updraft/vm_hosts/VmHosts.h"
#include "updraft/vm_hosts/VmSnapshots.h"

#include <algorithm>
#include <filesystem>

namespace updraft::agent
{

using base::Json;
using Op = fleet::VmEntry::Op;

VmRunner::VmRunner(io::Scheduler& scheduler, Options options, Host host, const std::string& registryJson)
    : m_scheduler(scheduler),
      m_opt(std::move(options)),
      m_host(std::move(host)),
      m_owned(registryFrom(registryJson))
{
    if (!m_opt.hosts.empty())
    {
        return;
    }

    const auto quitting = [flag = m_quitting]
    {
        return flag->load();
    };

    m_opt.hosts = vm_hosts::VmHosts::allReal(m_opt.config, quitting);
}

std::vector<std::string> VmRunner::othersOn(vm_hosts::VmHost& host)
{
    std::vector<std::string> names;

    std::string why;
    for (const vm_hosts::VmOther& other : host.others(&why).value_or(std::vector<vm_hosts::VmOther>{}))
    {
        if (fleet::Vms::validOtherName(other.name))
        {
            names.push_back(other.name);
        }
    }

    return names;
}

// The names of the host's own VMs, for whoever may copy them: read aside, since a hypervisor may take its time.
void VmRunner::look()
{
    if (!m_opt.config.enabled || !m_opt.config.copyAny || m_looking)
    {
        return;
    }

    if (m_looker.joinable())
    {
        m_looker.join(); // the last one has already posted its result
    }

    m_looking = true;

    std::vector<std::pair<std::string, std::shared_ptr<vm_hosts::VmHost>>> hosts;

    for (const std::string& hypervisor : m_opt.config.hypervisors)
    {
        if (const auto it = m_opt.hosts.find(hypervisor); it != m_opt.hosts.end() && mayDrive(hypervisor))
        {
            hosts.push_back(*it);
        }
    }

    auto work = [this, alive = m_alive, hosts]
    {
        std::map<std::string, std::vector<std::string>> found;

        for (const auto& [hypervisor, host] : hosts)
        {
            for (const std::string& name : othersOn(*host))
            {
                found[hypervisor].push_back(name);
            }
        }

        auto keep = [this, alive, found]
        {
            if (!*alive)
            {
                return;
            }

            m_others = found;
            m_looking = false;
        };

        m_scheduler.post(std::move(keep));
    };

    m_looker = std::thread(std::move(work));
}

VmRunner::~VmRunner()
{
    *m_alive = false;
    *m_quitting = true; // a snapshot can take hours: its tool goes on without the agent

    if (m_looker.joinable())
    {
        m_looker.join();
    }

    if (m_worker.joinable())
    {
        m_worker.join(); // hypervisor tools are not killed halfway through making a VM
    }
}

std::vector<OwnedVm> VmRunner::registryFrom(const std::string& json)
{
    std::vector<OwnedVm> out;
    const auto parsed = Json::parse(json);

    if (!parsed || !parsed->isArray())
    {
        return out;
    }

    for (const Json& e : parsed->array())
    {
        OwnedVm v
        {
            e["name"].asString(), e["hypervisor"].asString(), e["id"].asString(), e["last"].asString(),
            vm_hosts::VmSnapshotList::fromJson(e["snapshots"]), e["boot_disk"].asBool(false), e["seeded"].asBool(false)
        };

        if (!VmRunner::knownLastOp(v.lastOp))
        {
            v.lastOp.clear();
        }

        if (fleet::Vms::validName(v.name) && fleet::Vms::knownHypervisor(v.hypervisor) && !v.id.empty())
        {
            out.push_back(std::move(v));
        }
    }

    return out;
}

std::string VmRunner::registryJson(const std::vector<OwnedVm>& owned)
{
    Json list = Json::Array{};

    for (const OwnedVm& v : owned)
    {
        Json json;

        json.set("name", v.name).set("hypervisor", v.hypervisor).set("id", v.id);

        if (!v.lastOp.empty())
        {
            json.set("last", v.lastOp);
        }

        if (v.bootDisk)
        {
            json.set("boot_disk", true);
        }

        if (v.seeded)
        {
            json.set("seeded", true);
        }

        if (v.snapshots)
        {
            json.set("snapshots", vm_hosts::VmSnapshotList::toJson(*v.snapshots));
        }

        list.push(std::move(json));
    }

    return list.dump();
}

const OwnedVm* VmRunner::find(const std::string& name) const
{
    const auto hasName = [&](const OwnedVm& v)
    {
        return v.name == name;
    };

    const auto it = std::ranges::find_if(m_owned, hasName);

    return it == m_owned.end() ? nullptr : &*it;
}

vm_hosts::VmHost* VmRunner::hostFor(const std::string& hypervisor) const
{
    const auto it = m_opt.hosts.find(hypervisor);

    return it == m_opt.hosts.end() ? nullptr : it->second.get();
}

std::string VmRunner::nativeArch()
{
    return base::Platform::currentArch() == base::Arch::Arm64 ? "arm64" : "amd64";
}

// A template does not say; it runs here, so it is taken to be the host's own.
std::string VmRunner::archOf(const fleet::VmEntry& e)
{
    return e.spec ? e.spec->arch : nativeArch();
}

bool VmRunner::mayDrive(const std::string& hypervisor) const
{
    return m_opt.userScope || fleet::Vms::overNetwork(hypervisor);
}

std::string VmRunner::imageRefusal(const fleet::VmEntry& e) const
{
    const auto it = m_opt.config.images.find(e.image);
    const vm_hosts::VmHost* host = hostFor(e.hypervisor);

    if (it == m_opt.config.images.end())
    {
        return "image";
    }

    return host ? host->imageRefusal(it->second) : "hypervisor-off";
}

std::string VmRunner::sourceRefusal(const fleet::VmEntry& e) const
{
    if (!e.image.empty())
    {
        return imageRefusal(e);
    }

    if (!e.fromVm.empty())
    {
        return m_opt.config.copyAny ? "" : "copy-off";
    }

    if (!e.templateName.empty())
    {
        return m_opt.config.templates.contains(e.templateName) ? "" : "template";
    }

    if (e.copyOf.empty())
    {
        return {};
    }

    const OwnedVm* source = find(e.copyOf);

    if (!source)
    {
        return "no-source";
    }

    return source->hypervisor == e.hypervisor ? "" : "source-hypervisor";
}

std::string VmRunner::createRefusal(const fleet::VmEntry& e, int* creates) const
{
    const AgentConfig::Vms& vms = m_opt.config;

    if (!mayDrive(e.hypervisor))
    {
        return "needs-user";
    }

    if (std::ranges::find(vms.hypervisors, e.hypervisor) == vms.hypervisors.end())
    {
        return "hypervisor-off";
    }

    if (const std::string why = sourceRefusal(e); !why.empty())
    {
        return why;
    }

    const auto net = vms.networks.find(e.network);
    if (net == vms.networks.end() || net->second.on(e.hypervisor).empty())
    {
        return "network";
    }

    if (find(e.name))
    {
        return "exists";
    }

    if (e.spec &&
        (e.spec->memoryMib > vms.maxMemoryMib || e.spec->diskGib > vms.maxDiskGib || e.spec->cpus > vms.maxCpus))
    {
        return "limit";
    }

    if (int(m_owned.size()) + ++*creates > vms.maxVms)
    {
        return "limit";
    }

    const std::string arch = archOf(e);

    if (fleet::Vms::hostArchOnly(e.hypervisor) && arch != nativeArch())
    {
        return "arch";
    }

    if (e.boot == "ipxe-disk" && (m_opt.bootUrl.empty() || !m_opt.ipxeFor.contains(arch)))
    {
        return "boot";
    }

    return {};
}

std::string VmRunner::ownedRefusal(const fleet::VmEntry& e) const
{
    const OwnedVm* vm = find(e.name);

    if (!vm)
    {
        return "not-ours";
    }

    if (!mayDrive(vm->hypervisor))
    {
        return "needs-user";
    }

    if (!fleet::Vms::usesSnapshot(e.op))
    {
        return {};
    }

    const auto& on = m_opt.config.hypervisors;
    const vm_hosts::VmHost* host = hostFor(vm->hypervisor);

    if (!host || std::ranges::find(on, vm->hypervisor) == on.end())
    {
        return "hypervisor-off";
    }

    if (m_opt.config.maxSnapshots == 0)
    {
        return "snapshots-off";
    }

    return host->snapshotsUnsupported().empty() ? "" : "snapshots-unsupported";
}

std::string VmRunner::refusal(const fleet::Vms& vms) const
{
    if (!m_opt.config.enabled)
    {
        return "vms-off";
    }

    int creates = 0;
    for (const fleet::VmEntry& e : vms.vms)
    {
        const std::string why = e.op == Op::Create ? createRefusal(e, &creates) : ownedRefusal(e);
        if (!why.empty())
        {
            return why;
        }
    }

    return m_running ? "busy" : "";
}

std::string VmRunner::picture(const std::string& name, Picture* out) const
{
    if (!m_opt.config.enabled)
    {
        return "vms-off";
    }

    if (!m_opt.config.pictures)
    {
        return "pictures-off";
    }

    const OwnedVm* vm = find(name);

    if (!vm)
    {
        return "not-ours";
    }

    if (!mayDrive(vm->hypervisor))
    {
        return "needs-user";
    }

    const auto it = m_opt.hosts.find(vm->hypervisor);

    const auto& on = m_opt.config.hypervisors;
    if (it == m_opt.hosts.end() || std::ranges::find(on, vm->hypervisor) == on.end())
    {
        return "hypervisor-off";
    }

    if (!it->second->picturesUnsupported().empty())
    {
        return "pictures-unsupported";
    }

    if (out)
    {
        *out = [host = it->second, id = vm->id](std::string* image)
        {
            return pictureOf(*host, id, image);
        };
    }

    return {};
}

// The tool writes a file, in a folder of its own that only this account can open; it is read and gone again.
std::string VmRunner::pictureOf(vm_hosts::VmHost& host, const std::string& id, std::string* image)
{
    if (host.power(id) != vm_hosts::VmPower::Running)
    {
        return "it is not running";
    }

    std::error_code ec;
    const auto folder = std::filesystem::temp_directory_path(ec) /
                        ("updraft-picture-" + base::Crypto::toHex(base::Crypto::randomBytes(12)));

    if (ec || !std::filesystem::create_directory(folder, ec))
    {
        return "no temporary folder";
    }

    std::filesystem::permissions(folder, std::filesystem::perms::owner_all, ec);

    const std::string file = base::Fs::utf8(folder / "screen.png");
    std::string why = ec ? "no temporary folder" : host.picture(id, file);

    if (why.empty())
    {
        *image = base::Fs::readFile(file, kMaxPicture).value_or("");
    }

    std::filesystem::remove_all(folder, ec);

    if (!why.empty())
    {
        return why;
    }

    return pictureType(*image).empty() ? "the hypervisor gave no picture" : "";
}

std::string VmRunner::pictureType(std::string_view image)
{
    return image.starts_with("\x89PNG\r\n\x1a\n")                  ? "png"
           : image.starts_with("P6\n") || image.starts_with("P6 ") ? "ppm"
                                                                   : "";
}

bool VmRunner::start(const std::string& id, const fleet::Vms& vms)
{
    if (!refusal(vms).empty())
    {
        return false;
    }

    if (m_worker.joinable())
    {
        m_worker.join(); // the last one has already posted its result
    }

    m_running = true;
    m_runningId = id;

    if (m_host.running)
    {
        m_host.running(id);
    }

    m_workerView = m_owned;
    m_workerBoot = { m_opt.bootUrl, m_opt.ipxeFor };

    auto work = [this, alive = m_alive, id, vms]
    {
        runAll(id, vms, alive);
    };

    m_worker = std::thread(std::move(work));

    if (m_host.log)
    {
        m_host.log("info", "command " + id + ": " + std::to_string(vms.vms.size()) + " virtual machine(s)");
    }

    return true;
}

void VmRunner::runAll(const std::string& id, const fleet::Vms& vms, const std::shared_ptr<bool>& alive)
{
    ScriptRunner::Options options;
    options.maxOutput = m_opt.maxOutput;
    options.lastSeq = 1; // after the "started" result

    options.onChunk = [this, alive, id](ScriptChunk chunk)
    {
        postChunk(alive, id, chunk);
    };

    OutputChunker out(options);

    Step last
    {
        "applied",
        {},
        {}
    };

    const auto wrong = preflight(vms.vms, out);

    if (wrong)
    {
        last = *wrong;
    }

    for (const fleet::VmEntry& entry : wrong ? std::vector<fleet::VmEntry>{} : vms.vms)
    {
        if (last.outcome != "applied")
        {
            out.add("out", entry.name + ": skipped\n");
            continue;
        }

        last = runEntry(entry, out);
    }

    out.finish();

    auto reportResult = [this, alive, id, last]
    {
        if (*alive)
        {
            onDone(id, last);
        }
    };

    m_scheduler.post(std::move(reportResult));
}

void VmRunner::postChunk(const std::shared_ptr<bool>& alive, const std::string& id, const ScriptChunk& chunk)
{
    auto deliver = [this, alive, id, chunk]
    {
        if (*alive && m_host.chunk)
        {
            m_host.chunk(id, chunk);
        }
    };

    m_scheduler.post(std::move(deliver));
}

void VmRunner::onDone(const std::string& id, const Step& last)
{
    m_running = false;

    if (m_host.running)
    {
        m_host.running({});
    }

    if (m_host.result)
    {
        m_host.result(id, last.outcome, last.code, last.detail);
    }
}

void VmRunner::resume(const std::string& runningId)
{
    if (runningId.empty())
    {
        return;
    }

    if (m_host.running)
    {
        m_host.running({});
    }

    if (m_host.result)
    {
        m_host.result(
            runningId, "failed", "interrupted",
            "the agent stopped while it ran; the VMs it made are kept as its own, and a snapshot or revert it was doing may be half done");
    }
}

VmRunner::Step VmRunner::runEntry(const fleet::VmEntry& e, OutputChunker& out)
{
    const Step step = e.op == Op::Create               ? create(e, out)
                      : fleet::Vms::usesSnapshot(e.op) ? snapshotOp(e, out)
                                                       : simpleOp(e, out);

    if (step.outcome != "applied")
    {
        out.add("err", e.name + ": " + step.code + (step.detail.empty() ? "" : ": " + step.detail) + "\n");
    }

    return step;
}

const OwnedVm* VmRunner::seen(const std::string& name) const
{
    const auto hasName = [&](const OwnedVm& v)
    {
        return v.name == name;
    };

    const auto it = std::ranges::find_if(m_workerView, hasName);

    return it == m_workerView.end() ? nullptr : &*it;
}

// Right before the copy, since an entry before this one may have stopped it. What a hypervisor cannot tell about sizes
// does not stop a copy; not knowing whether the VM is off does.
std::optional<VmRunner::Step> VmRunner::copyProblem(vm_hosts::VmHost& host, const OwnedVm& source) const
{
    vm_hosts::VmPower power = host.power(source.id);

    if (host.savedLooksStopped() && power == vm_hosts::VmPower::Stopped && source.lastOp == "suspended")
    {
        power = vm_hosts::VmPower::Suspended;
    }

    return power == vm_hosts::VmPower::Stopped ? copyProblem(power, host.source(source.id)) : copyProblem(power, {});
}

std::optional<VmRunner::Step> VmRunner::copyProblem(vm_hosts::VmPower power, const vm_hosts::VmSource& size) const
{
    if (power == vm_hosts::VmPower::Unknown)
    {
        return Step
        {
            "failed",
            "source-state",
            fleet::Vms::copyReason("source-state")
        };
    }

    if (power != vm_hosts::VmPower::Stopped)
    {
        return Step
        {
            "failed",
            "source-on",
            "it is " + vm_hosts::VmSnapshots::powerText(power) + ": shut it down first"
        };
    }

    if (size.diskBytes > std::int64_t(m_opt.config.maxDiskGib) * 1024 * 1024 * 1024)
    {
        return Step
        {
            "failed",
            "source-disk",
            "its disk has " + base::Text::bytesIec(double(size.diskBytes)) + " and the owner allows " +
                std::to_string(m_opt.config.maxDiskGib) + " GiB"
        };
    }

    if (size.copyBytes < 0 || size.freeBytes < 0 ||
        size.copyBytes + vm_hosts::VmSnapshots::kReserveBytes <= size.freeBytes)
    {
        return std::nullopt;
    }

    return Step
    {
        "failed",
        "disk-space",
        "the copy needs " +
            base::Text::bytesIec(double(size.copyBytes + vm_hosts::VmSnapshots::kReserveBytes)) +
            " and there is " + base::Text::bytesIec(double(size.freeBytes)) + " free"
    };
}

// The hypervisor's own list is asked each time, right before the copy: names are not the agent's to keep.
std::optional<VmRunner::Step> VmRunner::findOther(vm_hosts::VmHost& host, const fleet::VmEntry& e,
                                                  vm_hosts::VmCreate* c) const
{
    const auto no = [&](const std::string& code, const std::string& detail = {})
    {
        return Step
        {
            "failed",
            code,
            "“" + e.fromVm + "”: " + (detail.empty() ? fleet::Vms::copyReason(code) : detail)
        };
    };

    std::string why;
    auto all = host.others(&why);

    if (!all)
    {
        return no("tool", why);
    }

    const auto matches = [&](const vm_hosts::VmOther& o)
    {
        return o.name != e.fromVm;
    };

    std::erase_if(*all, matches);

    if (all->size() != 1)
    {
        return no(all->empty() ? "no-source" : "source-ambiguous");
    }

    const vm_hosts::VmOther& vm = all->front();

    c->templateRef = vm.templateRef;
    c->sourceId = vm.sourceId;

    const std::string id = vm.sourceId.empty() ? vm.templateRef : vm.sourceId;
    const vm_hosts::VmPower power = vm.power == vm_hosts::VmPower::Unknown ? host.power(id) : vm.power;
    const auto wrong = copyProblem(power, vm.size.diskBytes < 0 ? host.source(id) : vm.size);

    return wrong ? std::optional(no(wrong->code, wrong->detail)) : std::nullopt;
}

// Nothing is left of a copy that failed, unless it cannot be deleted either: then it stays the agent's own.
void VmRunner::discard(vm_hosts::VmHost& host, const std::string& id, Step* failed, const fleet::VmEntry& e)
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

    record({ e.name, e.hypervisor, id, "created", vm_hosts::VmSnapshotList{} }, true);
    failed->detail += "; what was copied is still there: " + why;
}

// The new VM's disk, from an image the owner listed, and the seed disk beside it.
std::optional<VmRunner::Step> VmRunner::fromImage(const vm_hosts::VmHost& host, const fleet::VmEntry& e,
                                                  vm_hosts::VmCreate* c) const
{
    const AgentConfig::Vms::Image& image = m_opt.config.images.at(e.image);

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
            return Step
            {
                "failed",
                "image-seed",
                why
            };
        }
    }

    c->disk = base + "-disk." + host.diskFormat();

    const auto exec = m_opt.imageTool ? m_opt.imageTool
                                      : vm_hosts::VmHost::processExec(vm_hosts::VmHost::kSnapshotTimeoutMs, {}, true);
    const auto written = vm_hosts::DiskImage(m_opt.config.qemuImg, exec)
                             .write(image.file, image.format, c->disk, host.diskFormat(), e.spec->diskGib);

    return written.code.empty() ? std::nullopt
                                : std::optional(Step
                                {
                                    "failed",
                                    written.code,
                                    e.image + ": " + written.detail
                                });
}

std::optional<VmRunner::Step> VmRunner::findSource(vm_hosts::VmHost& host, const fleet::VmEntry& entry,
                                                   vm_hosts::VmCreate* order, bool* seeded) const
{
    if (!entry.fromVm.empty())
    {
        return findOther(host, entry, order);
    }

    if (entry.copyOf.empty())
    {
        return std::nullopt;
    }

    const OwnedVm* source = seen(entry.copyOf);

    if (!source || source->hypervisor != entry.hypervisor)
    {
        return Step
        {
            "failed",
            "no-source",
            fleet::Vms::copyReason("no-source")
        };
    }

    order->sourceId = source->id;
    order->sourceHasBootDisk = source->bootDisk;

    *seeded = source->seeded;
    auto wrong = copyProblem(host, *source);

    if (wrong)
    {
        wrong->detail = entry.copyOf + ": " + wrong->detail;
    }

    return wrong;
}

std::optional<VmRunner::Step> VmRunner::writeBootDisk(const fleet::VmEntry& entry, bool seededCopy,
                                                      vm_hosts::VmCreate* order) const
{
    if (entry.boot == "ipxe-disk")
    {
        const std::string arch = archOf(entry);
        const auto archEnum = arch == "arm64" ? fleet::BootProfile::Arch::Arm64 : fleet::BootProfile::Arch::Amd64;

        order->bootDisk = base::Fs::utf8(base::Fs::path(order->dir) / (entry.name + "-boot.img"));

        if (const std::string why =
                vm_hosts::BootDisk::write(order->bootDisk, archEnum, m_workerBoot.ipxeFor.at(arch), m_workerBoot.url);
            !why.empty())
        {
            return Step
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
            return Step
            {
                "failed",
                "image-seed",
                why
            };
        }
    }

    return std::nullopt;
}

VmRunner::Step VmRunner::judged(const fleet::VmEntry& entry, const vm_hosts::VmCreated& made)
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

std::string VmRunner::createdText(const fleet::VmEntry& entry, const OwnedVm& vm)
{
    const bool copy = !entry.copyOf.empty() || !entry.fromVm.empty();
    const std::string what = entry.spec ? archOf(entry) + ", " + std::to_string(entry.spec->cpus) + " CPUs, " +
                                              std::to_string(entry.spec->memoryMib) + " MiB, " +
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

VmRunner::Step VmRunner::startNew(vm_hosts::VmHost& host, OwnedVm vm, OutputChunker& out)
{
    if (const std::string why = host.start(vm.id); !why.empty())
    {
        return { "failed", "tool", why };
    }

    vm.lastOp = "started";
    record(vm, true);
    out.add("out", vm.name + ": started\n");
    return { "applied", {}, {} };
}

// Made, its MAC read back (a hypervisor that picked another one fails the entry, the VM kept so it can be deleted),
// then started when asked. The boot disk is written for this VM and removed once the hypervisor has its copy.
VmRunner::Step VmRunner::create(const fleet::VmEntry& entry, OutputChunker& out)
{
    vm_hosts::VmHost* host = hostFor(entry.hypervisor);

    if (!host)
    {
        return { "failed", "hypervisor-off", entry.hypervisor + " is not available here" };
    }

    vm_hosts::VmCreate order
    {
        entry,
        m_opt.config.dir,
        entry.templateName.empty() ? std::string()
                                   : m_opt.config.templates.at(entry.templateName),
        {},
        m_opt.config.networks.at(entry.network)
    };

    const bool copy = !entry.copyOf.empty() || !entry.fromVm.empty();
    bool seeded = !entry.image.empty() && !m_opt.config.images.at(entry.image).seed.empty();

    if (const auto wrong = findSource(*host, entry, &order, &seeded))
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

    Step failed = judged(entry, made);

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
        record(vm, true);
    }

    if (!failed.code.empty())
    {
        return failed;
    }

    out.add("out", createdText(entry, vm));
    return entry.start ? startNew(*host, vm, out) : Step{ "applied", {}, {} };
}

namespace
{

const SimpleOp kSimpleOps[] =
{
    {
        Op::Start,
        &vm_hosts::VmHost::start,
        "started"
    },
    {
        Op::Stop,
        &vm_hosts::VmHost::stop,
        "stopped"
    },
    {
        Op::Suspend,
        &vm_hosts::VmHost::suspend,
        "suspended"
    },
    {
        Op::Resume,
        &vm_hosts::VmHost::resume,
        "resumed"
    },
    {
        Op::Delete,
        &vm_hosts::VmHost::remove,
        "deleted"
    },
};

}

bool VmRunner::knownLastOp(const std::string& op)
{
    const auto matches = [&](const SimpleOp& s)
    {
        return op == s.done && s.op != Op::Delete;
    };

    return op == "created" || op == "reverted" || std::any_of(std::begin(kSimpleOps), std::end(kSimpleOps), matches);
}

std::optional<VmRunner::Step> VmRunner::preflight(const std::vector<fleet::VmEntry>& entries, OutputChunker& out)
{
    for (const fleet::VmEntry& e : entries)
    {
        if (!fleet::Vms::usesSnapshot(e.op))
        {
            continue;
        }

        const auto hasName = [&](const OwnedVm& v)
        {
            return v.name == e.name;
        };

        const auto it = std::ranges::find_if(m_workerView, hasName);
        vm_hosts::VmHost* host = it == m_workerView.end() ? nullptr : hostFor(it->hypervisor);

        if (!host)
        {
            return Step
            {
                "failed",
                "not-ours",
                e.name + " was not created by this agent"
            };
        }

        const vm_hosts::VmSnapshots::Step step =
            vm_hosts::VmSnapshots(*host, m_opt.config, it->id, it->snapshots).check(e);

        if (step.code.empty())
        {
            continue;
        }

        out.add("err", e.name + ": " + step.code + ": " + step.detail + "\n");

        if (entries.size() > 1)
        {
            out.add("out", "nothing in this command was done\n");
        }

        return Step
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
VmRunner::Step VmRunner::snapshotOp(const fleet::VmEntry& e, OutputChunker& out)
{
    const auto hasName = [&](const OwnedVm& v)
    {
        return v.name == e.name;
    };

    const auto it = std::ranges::find_if(m_workerView, hasName);
    vm_hosts::VmHost* host = it == m_workerView.end() ? nullptr : hostFor(it->hypervisor);

    if (!host)
    {
        return { "failed", "not-ours", e.name + " was not created by this agent" };
    }

    OwnedVm vm = *it;
    const std::string lastOp = vm.lastOp;
    const auto known = vm.snapshots;

    vm.snapshots.reset();

    if (e.op == Op::Revert)
    {
        vm.lastOp.clear();
    }

    record(vm, true);

    const vm_hosts::VmSnapshots::Step step = vm_hosts::VmSnapshots(*host, m_opt.config, vm.id, known).run(e);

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

VmRunner::Step VmRunner::simpleOp(const fleet::VmEntry& e, OutputChunker& out)
{
    const auto hasName = [&](const OwnedVm& v)
    {
        return v.name == e.name;
    };

    const auto it = std::ranges::find_if(m_workerView, hasName);

    if (it == m_workerView.end())
    {
        return { "failed", "not-ours", e.name + " was not created by this agent" };
    }

    vm_hosts::VmHost* host = hostFor(it->hypervisor);

    if (!host)
    {
        return { "failed", "hypervisor-off", it->hypervisor + " is not available here" };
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

    if (const std::string why = (host->*op->call)(it->id); !why.empty())
    {
        return { "failed", "tool", why };
    }

    out.add("out", e.name + ": " + op->done + "\n");

    OwnedVm vm = *it;
    vm.lastOp = op->done;

    record(vm, e.op != Op::Delete);
    return { "applied", {}, {} };
}

// The worker's own view and the engine's record are kept the same; the record is saved at once, so a VM made just
// before the agent stops is still known as its own.
void VmRunner::record(OwnedVm vm, bool add)
{
    const auto drop = [&](std::vector<OwnedVm>& list)
    {
        const auto hasName = [&](const OwnedVm& v)
        {
            return v.name == vm.name;
        };

        std::erase_if(list, hasName);
    };

    drop(m_workerView);

    if (add)
    {
        m_workerView.push_back(vm);
    }

    auto path = [this, alive = m_alive, vm, add]
    {
        if (!*alive)
        {
            return;
        }

        const auto hasName = [&](const OwnedVm& v)
        {
            return v.name == vm.name;
        };

        std::erase_if(m_owned, hasName);

        if (add)
        {
            m_owned.push_back(vm);
        }

        if (m_host.save)
        {
            m_host.save(registryJson(m_owned));
        }
    };

    m_scheduler.post(std::move(path));
}

} // namespace updraft::agent
