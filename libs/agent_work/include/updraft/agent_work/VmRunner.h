// +--------------------------------------------------------------------------------------------------+
// | File:        VmRunner.h                                                                          |
// | Description: Runs signed virtual machine commands one at a time, touching only machines the      |
// |              agent created.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_run/OutputChunker.h"
#include "updraft/agent_run/ScriptChunk.h"
#include "updraft/agent_work/Export.h"
#include "updraft/io/Scheduler.h"
#include "updraft/machine_facts/OwnedVm.h"
#include "updraft/vm_hosts/VmCreate.h"
#include "updraft/vm_hosts/VmCreated.h"
#include "updraft/vm_hosts/VmHost.h"
#include "updraft/vm_hosts/VmPower.h"
#include "updraft/vm_hosts/VmSource.h"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// Signed vm commands, one at a time on a worker thread. The owner's vms settings decide everything a command may use
// (hypervisors, templates, networks, limits); the agent keeps a record of the VMs it created (by .vmx path or the
// hypervisor's id, never by name alone) and starts, stops, suspends, resumes, deletes, snapshots or reverts only those.
// A command that is running is never stopped or paused part-way: a hypervisor tool cut off while it makes a VM leaves
// it half made.

namespace updraft::agent
{

class UPDRAFT_AGENT_WORK_EXPORT VmRunner
{
public:
    struct Host
    {
        std::function<void(const std::string& commandId, const ScriptChunk&)> chunk;
        std::function<void(const std::string& commandId, const std::string& outcome, const std::string& code,
                           const std::string& detail)>
            result;
        std::function<void(const std::string& registryJson)> save;
        std::function<void(const std::string& commandId)> running; // kept across a restart; "" once it ended
        std::function<void(const std::string& level, const std::string& message)> log;
    };

    struct Options
    {
        AgentConfig::Vms config;
        bool userScope = true;
        std::size_t maxOutput = 1024 * 1024;
        std::string bootUrl;                        // http://<boot server>/boot.ipxe; "" = no ipxe-disk boot
        std::map<std::string, std::string> ipxeFor; // arch -> verified ipxe.efi path for its boot disk
        // hypervisor -> its host; empty = every known one through its tools
        std::map<std::string, std::shared_ptr<vm_hosts::VmHost>> hosts;
        vm_hosts::VmHost::Exec imageTool; // runs qemu-img; empty = the real one
    };

    VmRunner(io::Scheduler& scheduler, Options options, Host host, const std::string& registryJson);
    ~VmRunner();
    VmRunner(const VmRunner&) = delete;
    VmRunner& operator=(const VmRunner&) = delete;

    // "" or the first reason: vms-off, needs-user, hypervisor-off, template, network, limit, exists, arch, not-ours,
    // boot, busy, snapshots-off, snapshots-unsupported, no-source, source-hypervisor.
    std::string refusal(const fleet::Vms& vms) const;
    bool start(const std::string& id, const fleet::Vms& vms);
    // What a VM's screen shows: "" and a job to run on any thread ("" and the image, or why not), or a refusal:
    // vms-off, pictures-off, not-ours, needs-user, hypervisor-off, pictures-unsupported.
    using Picture = std::function<std::string(std::string* image)>;
    std::string picture(const std::string& name, Picture* out) const;
    static std::string pictureType(std::string_view image); // png, ppm; "" for anything else
    static constexpr std::int64_t kMaxPicture = 32 * 1024 * 1024;

    bool idle() const { return !m_running; }

    bool runs(const std::string& id) const { return m_running && m_runningId == id; }

    // A command that was running when the agent stopped ends as failed (interrupted): the VMs it made are kept.
    void resume(const std::string& runningId);

    const std::vector<OwnedVm>& owned() const { return m_owned; }

    // The names of all VMs on the host, by hypervisor, as the last look() found them; empty unless the owner lets any
    // be copied. The boot server's address and loaders, once a boot helper has named its network.
    void setBoot(std::string url, std::map<std::string, std::string> ipxeFor)
    {
        m_opt.bootUrl = std::move(url);
        m_opt.ipxeFor = std::move(ipxeFor);
    }

    void look();

    const std::map<std::string, std::vector<std::string>>& others() const { return m_others; }

    static std::vector<OwnedVm> registryFrom(const std::string& json);
    static std::string registryJson(const std::vector<OwnedVm>& owned);
    static std::string nativeArch(); // arm64 | amd64
    static bool knownLastOp(const std::string& op);

private:
    struct Step
    {
        std::string outcome;
        std::string code;
        std::string detail;
    };

    static std::string pictureOf(vm_hosts::VmHost& host, const std::string& id, std::string* image);
    // Hypervisors on this machine run as a user, so only the per-user agent drives them.
    bool mayDrive(const std::string& hypervisor) const;
    static std::string archOf(const fleet::VmEntry& e);
    std::string imageRefusal(const fleet::VmEntry& e) const;
    std::optional<Step> fromImage(const vm_hosts::VmHost& host, const fleet::VmEntry& e, vm_hosts::VmCreate* c) const;
    std::string sourceRefusal(const fleet::VmEntry& e) const; // of the template or the VM to copy
    std::optional<Step> copyProblem(vm_hosts::VmPower power, const vm_hosts::VmSource& size) const;
    std::optional<Step> findOther(vm_hosts::VmHost& host, const fleet::VmEntry& e, vm_hosts::VmCreate* c) const;
    std::optional<Step> copyProblem(vm_hosts::VmHost& host,
                                    const OwnedVm& source) const; // looked at right before it is copied
    void discard(vm_hosts::VmHost& host, const std::string& id, Step* failed,
                 const fleet::VmEntry& e);              // a copy that failed
    const OwnedVm* seen(const std::string& name) const; // on the worker, what a command may see
    std::string createRefusal(const fleet::VmEntry& e, int* creates) const;
    std::string ownedRefusal(const fleet::VmEntry& e) const;
    const OwnedVm* find(const std::string& name) const;
    Step runEntry(const fleet::VmEntry& e, OutputChunker& out);
    static std::vector<std::string> othersOn(vm_hosts::VmHost& host); // the names that may be reported
    // The worker's part of start(); `alive` is looked at on the engine's thread only.
    void runAll(const std::string& id, const fleet::Vms& vms, const std::shared_ptr<bool>& alive);
    void postChunk(const std::shared_ptr<bool>& alive, const std::string& id, const ScriptChunk& chunk);
    void onDone(const std::string& id, const Step& last);
    Step create(const fleet::VmEntry& entry, OutputChunker& out);
    // Steps of create(); what they return went wrong.
    std::optional<Step> findSource(vm_hosts::VmHost& host, const fleet::VmEntry& entry, vm_hosts::VmCreate* order,
                                   bool* seeded) const;
    std::optional<Step> writeBootDisk(const fleet::VmEntry& entry, bool seededCopy, vm_hosts::VmCreate* order) const;
    static Step judged(const fleet::VmEntry& entry, const vm_hosts::VmCreated& made); // without a code when all is well
    static std::string createdText(const fleet::VmEntry& entry, const OwnedVm& vm);
    Step startNew(vm_hosts::VmHost& host, OwnedVm vm, OutputChunker& out);
    // Every snapshot entry looked at before the first entry runs, so a command that cannot be done whole changes
    // nothing.
    std::optional<Step> preflight(const std::vector<fleet::VmEntry>& entries, OutputChunker& out);
    Step snapshotOp(const fleet::VmEntry& e, OutputChunker& out);
    Step simpleOp(const fleet::VmEntry& e, OutputChunker& out);
    void record(OwnedVm vm, bool add); // posted to the engine's thread
    vm_hosts::VmHost* hostFor(const std::string& hypervisor) const;

    io::Scheduler& m_scheduler;
    Options m_opt;
    Host m_host;
    std::vector<OwnedVm> m_owned;      // engine thread only
    std::vector<OwnedVm> m_workerView; // the worker's copy while a command runs

    struct Boot
    {
        std::string url;
        std::map<std::string, std::string> ipxeFor;
    };

    Boot m_workerBoot; // likewise: setBoot() may change the options while it runs
    bool m_running = false;
    std::string m_runningId;
    std::thread m_worker;
    std::thread m_looker;
    bool m_looking = false;
    std::map<std::string, std::vector<std::string>> m_others;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    std::shared_ptr<std::atomic<bool>> m_quitting = std::make_shared<std::atomic<bool>>(false);
};

} // namespace updraft::agent
