// +--------------------------------------------------------------------------------------------------+
// | File:        FilesStart.h                                                                        |
// | Description: The file operations of the machine, while its owner allows them.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PartContext.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent_run/MachineFiles.h"

#include <memory>

namespace updraft::agent
{

// The file operations of the machine, while its owner allows them.
class FilesStart
{
public:
    static void start(const PartContext& c, std::unique_ptr<MachineFiles>& part, TrustKeeper& trust);

private:
    static std::vector<std::string> own(const AgentConfig& c); // what nobody gets at
    static bool allowed(const Trust& trust, const files::Operation& op);
};

} // namespace updraft::agent
