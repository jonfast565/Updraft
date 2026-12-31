// +--------------------------------------------------------------------------------------------------+
// | File:        VmMaker.h                                                                           |
// | Description: Makes one VM: finds what it is made from, writes its boot disk, has the hypervisor  |
// |              create it, checks what came out and starts it when asked.                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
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

// Makes one VM: finds what it is made from, writes its boot disk, has the hypervisor create it, checks what came out
// and starts it when asked.
class VmMaker
{
public:
    using Record = std::function<void(const OwnedVm& vm, bool add)>;

    VmMaker(const VmRunner::Options& options, const VmRunner::Boot& boot, const std::vector<OwnedVm>& view,
            Record record)
        : m_options(options),
          m_boot(boot),
          m_view(view),
          m_record(std::move(record)),
          m_ground(options)
    {}

    VmStep create(const fleet::VmEntry& entry, OutputChunker& out);

private:
    // Steps of create(); what they return went wrong.
    std::optional<VmStep> fromImage(const vm_hosts::VmHost& host, const fleet::VmEntry& e, vm_hosts::VmCreate* c) const;
    std::optional<VmStep> writeBootDisk(const fleet::VmEntry& entry, bool seededCopy, vm_hosts::VmCreate* order) const;
    static VmStep judged(const fleet::VmEntry& entry, const vm_hosts::VmCreated& made); // without a code: all is well
    static std::string createdText(const fleet::VmEntry& entry, const OwnedVm& vm);
    VmStep startNew(vm_hosts::VmHost& host, OwnedVm vm, OutputChunker& out);
    void discard(vm_hosts::VmHost& host, const std::string& id, VmStep* failed, const fleet::VmEntry& e);

    const VmRunner::Options& m_options;
    const VmRunner::Boot& m_boot;
    const std::vector<OwnedVm>& m_view;
    const Record m_record;
    const VmGround m_ground;
};

} // namespace updraft::agent
