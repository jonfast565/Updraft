// +--------------------------------------------------------------------------------------------------+
// | File:        VmWork.h                                                                            |
// | Description: Work on a virtual machine: never cut off part-way.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Work.h"

#include <memory>
#include <string>

namespace updraft::agent
{

class VmDesk;

// Work on a virtual machine: never cut off part-way.
class VmWork : public Work
{
public:
    explicit VmWork(const std::unique_ptr<VmDesk>& vms)
        : m_vms(vms)
    {}

    const char* name() const override { return "vm"; }

    bool holds(const WorkRef& work) const override;
    std::string inTheWay() const override;

private:
    const std::unique_ptr<VmDesk>& m_vms;
};

} // namespace updraft::agent
