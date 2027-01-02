// +--------------------------------------------------------------------------------------------------+
// | File:        ThisBoot.h                                                                          |
// | Description: The boot this machine runs since.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_facts/Export.h"
#include "updraft/model/BootMark.h"

namespace updraft::agent
{

// The boot this machine runs since.
class UPDRAFT_MACHINE_FACTS_EXPORT ThisBoot
{
public:
    static BootMark now();
};

} // namespace updraft::agent
