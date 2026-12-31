#include "updraft/agent_work/VmRunner.h"

#include "updraft/base/Arch.h"
#include "updraft/base/Platform.h"
#include "updraft/vm_hosts/VmHosts.h"
#include "vm/VmPicture.h"
#include "vm/VmRecord.h"
#include "vm/VmRefusals.h"
#include "vm/VmStep.h"
#include "vm/VmWork.h"

namespace updraft::agent
{

VmRunner::VmRunner(io::Scheduler& scheduler, Options options, Host host, const std::string& registryJson)
    : m_scheduler(scheduler),
      m_opt(std::move(options)),
      m_host(std::move(host)),
      m_owned(VmRecord::fromJson(registryJson))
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

    const VmGround ground(m_opt);
    for (const std::string& hypervisor : m_opt.config.hypervisors)
    {
        if (const auto it = m_opt.hosts.find(hypervisor); it != m_opt.hosts.end() && ground.mayDrive(hypervisor))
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

    const auto record = [this, alive = m_alive](const OwnedVm& vm, bool add)
    {
        postRecord(alive, vm, add);
    };

    auto work = [this, alive = m_alive, id, vms,
                 todo = std::make_shared<VmWork>(m_opt, Boot
                 {
                     m_opt.bootUrl,
                     m_opt.ipxeFor
                 }, m_owned, record)]
    {
        runAll(id, vms, alive, todo.get());
    };

    m_worker = std::thread(std::move(work));

    if (m_host.log)
    {
        m_host.log("info", "command " + id + ": " + std::to_string(vms.vms.size()) + " virtual machine(s)");
    }

    return true;
}

void VmRunner::runAll(const std::string& id, const fleet::Vms& vms, const std::shared_ptr<bool>& alive, VmWork* work)
{
    ScriptRunner::Options options;
    options.maxOutput = m_opt.maxOutput;
    options.lastSeq = 1; // after the "started" result

    options.onChunk = [this, alive, id](ScriptChunk chunk)
    {
        postChunk(alive, id, chunk);
    };

    OutputChunker out(options);
    const VmStep last = work->run(vms, out);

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

void VmRunner::onDone(const std::string& id, const VmStep& last)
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

std::string VmRunner::nativeArch()
{
    return base::Platform::currentArch() == base::Arch::Arm64 ? "arm64" : "amd64";
}

std::string VmRunner::pictureType(std::string_view image)
{
    return image.starts_with("\x89PNG\r\n\x1a\n")                  ? "png"
           : image.starts_with("P6\n") || image.starts_with("P6 ") ? "ppm"
                                                                   : "";
}

std::vector<OwnedVm> VmRunner::registryFrom(const std::string& json)
{
    return VmRecord::fromJson(json);
}

std::string VmRunner::registryJson(const std::vector<OwnedVm>& owned)
{
    return VmRecord::toJson(owned);
}

bool VmRunner::knownLastOp(const std::string& op)
{
    return VmWork::knownLastOp(op);
}

std::string VmRunner::refusal(const fleet::Vms& vms) const
{
    const std::string why = VmRefusals(m_opt, m_owned).command(vms);

    return why.empty() && m_running ? "busy" : why;
}

std::string VmRunner::picture(const std::string& name, Picture* out) const
{
    const std::string why = VmRefusals(m_opt, m_owned).picture(name);
    if (!why.empty() || !out)
    {
        return why;
    }

    const OwnedVm* vm = VmRecord::find(m_owned, name);

    *out = [host = m_opt.hosts.at(vm->hypervisor), id = vm->id](std::string* image)
    {
        return VmPicture::take(*host, id, image);
    };

    return {};
}

// The record is saved at once, so a VM made just before the agent stops is still known as its own.
void VmRunner::postRecord(const std::shared_ptr<bool>& alive, const OwnedVm& vm, bool add)
{
    auto keep = [this, alive, vm, add]
    {
        if (!*alive)
        {
            return;
        }

        VmRecord::put(&m_owned, vm, add);

        if (m_host.save)
        {
            m_host.save(VmRecord::toJson(m_owned));
        }
    };

    m_scheduler.post(std::move(keep));
}

} // namespace updraft::agent
