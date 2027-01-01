// +--------------------------------------------------------------------------------------------------+
// | File:        FilesStart.h                                                                        |
// | Description: The file operations of the machine, while its owner allows them.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../files/QueueReports.h"
#include "PartContext.h"
#include "RunningParts.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/agent_run/MachineFiles.h"

#include <memory>

namespace updraft::agent
{

// The file operations of the machine, while its owner allows them.
class FilesStart
{
public:
    static void start(const PartContext& c, RunningParts& parts, TrustKeeper& trust);

private:
    static void startJobs(const PartContext& c, RunningParts& parts);
    static std::unique_ptr<QueueReports> makeReports(const PartContext& c, const RunningParts& parts,
                                                     TrustKeeper& trust);
    static std::vector<std::string> own(const AgentConfig& c); // what nobody gets at
    static bool allowed(const Trust& trust, const files::Operation& op);
};

} // namespace updraft::agent
