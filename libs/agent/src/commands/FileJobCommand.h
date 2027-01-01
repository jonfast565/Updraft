// +--------------------------------------------------------------------------------------------------+
// | File:        FileJobCommand.h                                                                    |
// | Description: A file operation for this machine, whoever is or isn't connected.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandHandler.h"
#include "updraft/agent_run/FileJobs.h"
#include "updraft/agent_run/MachineFiles.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::agent
{

class TrustKeeper;

// A file operation for this machine, whoever is or isn't connected. It goes into the same queue as all others.
class FileJobCommand : public CommandHandler
{
public:
    FileJobCommand(const std::unique_ptr<MachineFiles>& files, const std::shared_ptr<FileJobs>& jobs,
                   const TrustKeeper& trust)
        : m_files(files),
          m_jobs(jobs),
          m_trust(trust)
    {}

    std::vector<fleet::CommandAction> actions() const override { return { fleet::CommandAction::FileJob }; }

    CommandResult run(const CommandOrder& order) override;

private:
    std::string refusal(const fleet::Command& c) const;

    const std::unique_ptr<MachineFiles>& m_files;
    const std::shared_ptr<FileJobs>& m_jobs;
    const TrustKeeper& m_trust;
};

} // namespace updraft::agent
