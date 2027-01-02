// +--------------------------------------------------------------------------------------------------+
// | File:        VmWork.h                                                                            |
// | Description: What a command does, on the worker's thread: one entry after the other, up to the   |
// |              first that fails.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/OutputChunker.h"
#include "updraft/agent_work/VmRunner.h"
#include "VmGround.h"
#include "VmStep.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace updraft::agent
{

// What a command does, on the worker's thread: one entry after the other, up to the first that fails. It sees the
// agent's VMs as they were when the command began, with what it changed since.
class VmWork
{
public:
    using Record = std::function<void(const OwnedVm& vm, bool add)>; // for the engine's own list, on its thread

    VmWork(const VmRunner::Options& options, VmRunner::Boot boot, std::vector<OwnedVm> view, Record record)
        : m_options(options),
          m_boot(std::move(boot)),
          m_view(std::move(view)),
          m_record(std::move(record)),
          m_ground(options)
    {}

    VmStep run(const fleet::Vms& vms, OutputChunker& out);

    static bool knownLastOp(const std::string& op);

private:
    VmStep runEntry(const fleet::VmEntry& e, OutputChunker& out);
    // Every snapshot entry looked at before the first entry runs, so a command that cannot be done whole changes
    // nothing.
    std::optional<VmStep> preflight(const std::vector<fleet::VmEntry>& entries, OutputChunker& out);
    VmStep make(const fleet::VmEntry& e, OutputChunker& out);
    VmStep snapshotOp(const fleet::VmEntry& e, OutputChunker& out);
    VmStep simpleOp(const fleet::VmEntry& e, OutputChunker& out);
    VmStep adopt(const fleet::VmEntry& e, OutputChunker& out);
    VmStep hold(const fleet::VmEntry& e, OutputChunker& out); // permanent, or no longer
    bool wentOff(vm_hosts::VmHost& host, const std::string& id) const;
    void record(const OwnedVm& vm, bool add);

    const VmRunner::Options& m_options;
    const VmRunner::Boot m_boot;
    std::vector<OwnedVm> m_view;
    const Record m_record;
    const VmGround m_ground;
};

} // namespace updraft::agent
