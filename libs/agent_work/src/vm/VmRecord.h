// +--------------------------------------------------------------------------------------------------+
// | File:        VmRecord.h                                                                          |
// | Description: The VMs this agent made, as they are kept: how they are written down and read       |
// |              again.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_facts/OwnedVm.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// The VMs this agent made, as they are kept: how they are written down and read again.
class VmRecord
{
public:
    static std::vector<OwnedVm> fromJson(const std::string& json);
    static std::string toJson(const std::vector<OwnedVm>& owned);
    static const OwnedVm* find(const std::vector<OwnedVm>& owned, const std::string& name); // null: not there
    static void put(std::vector<OwnedVm>* owned, const OwnedVm& vm, bool add);              // false: it is gone
};

} // namespace updraft::agent
