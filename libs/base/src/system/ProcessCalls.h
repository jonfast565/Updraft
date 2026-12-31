// +--------------------------------------------------------------------------------------------------+
// | File:        ProcessCalls.h                                                                      |
// | Description: How a system starts programs and finds them.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Process.h"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace updraft::base
{

// How a system starts programs and finds them.
class ProcessCalls
{
public:
    ProcessCalls() = default;
    ProcessCalls(const ProcessCalls&) = delete;
    ProcessCalls& operator=(const ProcessCalls&) = delete;
    virtual ~ProcessCalls() = default;

    virtual Process::Outcome run(const std::string& program, const std::vector<std::string>& args,
                                 const Process::Options& options) const = 0;
    // `env` null: this program's own. `logFile` "": nowhere.
    virtual bool startDetached(const std::string& program, const std::vector<std::string>& args,
                               const std::string& workingDir, const Environment* env, const std::string& logFile,
                               std::string* err) const = 0;

    virtual bool canPause() const { return true; }

    virtual std::int64_t ownPid() const = 0;
    virtual bool isAlive(std::int64_t pid) const = 0;
    virtual std::vector<std::string> arguments(int argc, char** argv) const = 0; // as UTF-8, without the program

    virtual bool isExecutable(const std::filesystem::path& file) const = 0;

    // The names a program may be found under.
    virtual std::vector<std::filesystem::path> candidates(const std::filesystem::path& p) const { return { p }; }

    virtual char listSeparator() const { return ':'; } // in PATH
};

} // namespace updraft::base
