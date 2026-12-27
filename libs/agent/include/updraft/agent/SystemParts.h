// +--------------------------------------------------------------------------------------------------+
// | File:        SystemParts.h                                                                       |
// | Description: The parts of the machine this runs on.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/WindowsHost.h"
#include "updraft/model/SystemKeeper.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// The parts of the machine this runs on. `ours`: other programs that work for Updraft here.
class UPDRAFT_AGENT_EXPORT SystemParts
{
public:
    static SystemKeeper::Parts here(const SystemKeeper::Cancelled& cancelled, const std::vector<std::string>& ours);

private:
    static WindowsHost windows(); // SystemWindows.cpp
};

} // namespace updraft::agent
