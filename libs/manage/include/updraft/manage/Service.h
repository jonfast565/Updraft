// +--------------------------------------------------------------------------------------------------+
// | File:        Service.h                                                                           |
// | Description: A service of a machine: its state, whether it starts with the system, and why it    |
// |              may not be controlled.                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/AtStart.h"
#include "updraft/manage/Export.h"
#include "updraft/manage/ServiceState.h"

#include <cstdint>
#include <string>

namespace updraft::manage
{

struct Service
{
    std::string name;
    std::string title;
    ServiceState state = ServiceState::Unknown;
    AtStart atStart = AtStart::Unknown;
    std::uint64_t pid = 0;
    std::string fixed; // why it is not to be controlled: own-service, system-service; "" = it is
    bool forbidden =
        false; // nobody can start it until that is changed ("disabled" on Windows); only told on the machine itself
};

} // namespace updraft::manage
