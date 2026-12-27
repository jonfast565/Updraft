// +--------------------------------------------------------------------------------------------------+
// | File:        List.h                                                                              |
// | Description: One list of a machine selector: its key, where it goes, how entries are checked and |
// |              how many fit.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/MachineSelector.h"

#include <cctype>

namespace updraft::fleet
{

struct List
{
    const char* key;
    std::vector<std::string> MachineSelector::Part::* list;
    bool (*valid)(const std::string&);
    std::size_t most;
};

} // namespace updraft::fleet
