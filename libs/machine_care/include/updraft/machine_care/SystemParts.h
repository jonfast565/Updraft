// +--------------------------------------------------------------------------------------------------+
// | File:        SystemParts.h                                                                       |
// | Description: The parts of the machine this runs on.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/Export.h"
#include "updraft/machine_facts/WindowsHost.h"
#include "updraft/model/SystemKeeper.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// The parts of the machine this runs on. `ours`: other programs that work for Updraft here.
class UPDRAFT_MACHINE_CARE_EXPORT SystemParts
{
public:
    static SystemKeeper::Parts here(const SystemKeeper::Cancelled& cancelled, const std::vector<std::string>& ours);

private:
    static WindowsHost windows(); // SystemWindows.cpp
};

} // namespace updraft::agent
