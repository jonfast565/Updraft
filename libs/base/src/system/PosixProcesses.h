// +--------------------------------------------------------------------------------------------------+
// | File:        PosixProcesses.h                                                                    |
// | Description: Processes on macOS, Linux and Haiku: posix_spawn and signals.                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ProcessCalls.h"

#include <spawn.h>
#include <string>
#include <sys/types.h>
#include <vector>

namespace updraft::base
{

// Processes on macOS, Linux and Haiku: posix_spawn and signals.
class PosixProcesses : public ProcessCalls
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

private:
    static void addActions(posix_spawn_file_actions_t* fa, const std::string& workingDir, const std::string& logFile);
    static short spawnFlags(const std::string& logFile);
    static void reapLater(pid_t pid);
};

} // namespace updraft::base
