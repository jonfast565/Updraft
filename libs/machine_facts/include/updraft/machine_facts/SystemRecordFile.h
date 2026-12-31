// +--------------------------------------------------------------------------------------------------+
// | File:        SystemRecordFile.h                                                                  |
// | Description: Where the agent writes down what it did about the operating system's settings, and  |
// |              which system that is.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_facts/Export.h"
#include "updraft/model/SystemKeeper.h"

#include <string>

namespace updraft::agent
{

// Where the agent writes down what it did about the operating system's settings, and which system that is.
class UPDRAFT_MACHINE_FACTS_EXPORT SystemRecordFile
{
public:
    static constexpr const char* kName = "/system.json"; // in the state folder
    static SystemKeeper::Store at(std::string file);     // for the agent alone to read
    static std::string here();                           // as in SystemItems::systems()
};

} // namespace updraft::agent
