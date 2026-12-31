// +--------------------------------------------------------------------------------------------------+
// | File:        NetbootStart.h                                                                      |
// | Description: The boot server role of this computer.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PartContext.h"
#include "updraft/agent_work/VmDesk.h"
#include "updraft/io/Reactor.h"

#include <memory>

namespace updraft::agent
{

class NetbootDesk;

// The boot server role of this computer.
class NetbootStart
{
public:
    static void start(const PartContext& c, std::unique_ptr<NetbootDesk>& part, io::Reactor* reactor,
                      const std::unique_ptr<VmDesk>& vms);
};

} // namespace updraft::agent
