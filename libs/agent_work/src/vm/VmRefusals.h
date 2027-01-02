// +--------------------------------------------------------------------------------------------------+
// | File:        VmRefusals.h                                                                        |
// | Description: Why the owner's settings, or what this agent made so far, keep something from being |
// |              done: "" when nothing does.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_work/VmRunner.h"
#include "VmGround.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// Why the owner's settings, or what this agent made so far, keep something from being done: "" when nothing does.
class VmRefusals
{
public:
    VmRefusals(const VmRunner::Options& options, const std::vector<OwnedVm>& owned)
        : m_options(options),
          m_owned(owned),
          m_ground(options)
    {}

    std::string command(const fleet::Vms& vms) const;
    std::string picture(const std::string& name) const;

private:
    std::string create(const fleet::VmEntry& e, int* creates) const;
    std::string adopt(const fleet::VmEntry& e) const;
    std::string owned(const fleet::VmEntry& e) const;
    std::string kept(const fleet::VmEntry& e, const OwnedVm& vm) const;
    std::string source(const fleet::VmEntry& e) const; // of the template or the VM to copy
    std::string image(const fleet::VmEntry& e) const;

    const VmRunner::Options& m_options;
    const std::vector<OwnedVm>& m_owned;
    const VmGround m_ground;
};

} // namespace updraft::agent
