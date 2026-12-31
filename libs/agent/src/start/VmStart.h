// +--------------------------------------------------------------------------------------------------+
// | File:        VmStart.h                                                                           |
// | Description: Virtual machines on this one.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PartContext.h"
#include "updraft/agent/MachineReports.h"

#include <memory>

namespace updraft::agent
{

class VmDesk;

// Virtual machines on this one.
class VmStart
{
public:
    static void start(const PartContext& c, std::unique_ptr<VmDesk>& part,
                      const std::unique_ptr<MachineReports>& reports);
};

} // namespace updraft::agent
