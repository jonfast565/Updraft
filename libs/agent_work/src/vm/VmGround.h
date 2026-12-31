// +--------------------------------------------------------------------------------------------------+
// | File:        VmGround.h                                                                          |
// | Description: The hypervisors of this machine as the owner's settings leave them, and which of    |
// |              them this agent may drive.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_work/VmRunner.h"

#include <string>

namespace updraft::agent
{

// The hypervisors of this machine as the owner's settings leave them, and which of them this agent may drive.
class VmGround
{
public:
    explicit VmGround(const VmRunner::Options& options)
        : m_options(options)
    {}

    vm_hosts::VmHost* host(const std::string& hypervisor) const; // null: not available here
    bool isOn(const std::string& hypervisor) const;              // the owner lets it be used
    // Hypervisors on this machine run as a user, so only the per-user agent drives them.
    bool mayDrive(const std::string& hypervisor) const;

    static std::string archOf(const fleet::VmEntry& e);

private:
    const VmRunner::Options& m_options;
};

} // namespace updraft::agent
