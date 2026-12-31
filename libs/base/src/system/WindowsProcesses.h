// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsProcesses.h                                                                  |
// | Description: Processes on Windows: CreateProcessW and jobs.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ProcessCalls.h"

#include <string>
#include <vector>

namespace updraft::base
{

// Processes on Windows: CreateProcessW and jobs.
class WindowsProcesses : public ProcessCalls
{
public:
    Process::Outcome run(const std::string& program, const std::vector<std::string>& args,
                         const Process::Options& options) const override;
    bool startDetached(const std::string& program, const std::vector<std::string>& args, const std::string& workingDir,
                       const Environment* env, const std::string& logFile, std::string* err) const override;
    std::int64_t ownPid() const override;
    bool isAlive(std::int64_t pid) const override;
    std::vector<std::string> arguments(int argc, char** argv) const override;
    bool isExecutable(const std::filesystem::path& file) const override;
    bool canPause() const override;
    std::vector<std::filesystem::path> candidates(const std::filesystem::path& p) const override;

    char listSeparator() const override { return ';'; }
};

} // namespace updraft::base
