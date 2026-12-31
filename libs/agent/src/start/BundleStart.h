// +--------------------------------------------------------------------------------------------------+
// | File:        BundleStart.h                                                                       |
// | Description: Files of this machine that the fleet may collect.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PartContext.h"
#include "updraft/agent_work/VmDesk.h"

#include <memory>

namespace updraft::agent
{

class BundleRunner;

// Files of this machine that the fleet may collect.
class BundleStart
{
public:
    static void start(const PartContext& c, std::unique_ptr<BundleRunner>& part, const std::unique_ptr<VmDesk>& vms);
};

} // namespace updraft::agent
