#pragma once
// Signed vm commands, one at a time on a worker thread. The owner's vms settings decide everything a command may use
// (hypervisors, templates, networks, limits); the agent keeps a record of the VMs it created (by .vmx path or UTM id,
// never by name alone) and starts, stops or deletes only those.

#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/Export.h"
#include "updraft/agent/ScriptRunner.h"
#include "updraft/agent/VmHost.h"
#include "updraft/io/Scheduler.h"

#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace updraft::agent {

struct UPDRAFT_AGENT_EXPORT OwnedVm {
    std::string name, hypervisor, id;
};

class UPDRAFT_AGENT_EXPORT VmRunner {
public:
    struct Host {
        std::function<void(const std::string &commandId, const ScriptChunk &)> chunk;
        std::function<void(const std::string &commandId, const std::string &outcome, const std::string &code, const std::string &detail)> result;
        std::function<void(const std::string &registryJson)> save;
        std::function<void(const std::string &commandId)> running;   // kept across a restart; "" once it ended
        std::function<void(const std::string &level, const std::string &message)> log;
    };
    struct Options {
        AgentConfig::Vms config;
        bool userScope = true;
        std::size_t maxOutput = 1024 * 1024;
        std::string bootUrl;                                // http://<boot server>/boot.ipxe; "" = no ipxe-disk boot
        std::map<std::string, std::string> ipxeFor;         // arch -> verified ipxe.efi path for its boot disk
        // hypervisor -> its host; empty = Fusion and UTM through their tools
        std::map<std::string, std::shared_ptr<VmHost>> hosts;
    };
    VmRunner(io::Scheduler &scheduler, Options options, Host host, const std::string &registryJson);
    ~VmRunner();
    VmRunner(const VmRunner &) = delete;
    VmRunner &operator=(const VmRunner &) = delete;

    // "" or the first reason: vms-off, needs-user, hypervisor-off, template, network, limit, exists, not-ours, boot, busy.
    std::string refusal(const fleet::Vms &vms) const;
    bool start(const std::string &id, const fleet::Vms &vms);
    // A command that was running when the agent stopped ends as failed (interrupted): the VMs it made are kept.
    void resume(const std::string &runningId);
    const std::vector<OwnedVm> &owned() const { return m_owned; }
    static std::vector<OwnedVm> registryFrom(const std::string &json);
    static std::string registryJson(const std::vector<OwnedVm> &owned);

private:
    struct Step {
        std::string outcome, code, detail;
    };
    std::string createRefusal(const fleet::VmEntry &e, int *creates) const;
    const OwnedVm *find(const std::string &name) const;
    Step runEntry(const fleet::VmEntry &e, OutputChunker &out);
    Step create(const fleet::VmEntry &e, OutputChunker &out);
    Step simpleOp(const fleet::VmEntry &e, OutputChunker &out);
    void record(OwnedVm vm, bool add);   // posted to the engine's thread
    VmHost *hostFor(const std::string &hypervisor) const;

    io::Scheduler &m_scheduler;
    Options m_opt;
    Host m_host;
    std::vector<OwnedVm> m_owned;        // engine thread only
    std::vector<OwnedVm> m_workerView;   // the worker's copy while a command runs
    bool m_running = false;
    std::thread m_worker;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
};

} // namespace updraft::agent
