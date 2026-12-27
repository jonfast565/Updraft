// +--------------------------------------------------------------------------------------------------+
// | File:        Detached.h                                                                          |
// | Description: Starts a program that goes on running by itself after this one has ended.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "EnvBlock.h"
#include "updraft/base/Environment.h"

#include <cstdlib>
#include <string>
#include <vector>
#ifndef _WIN32
#include <spawn.h>
#include <sys/types.h>
#endif

namespace updraft::base
{

class Detached
{
public:
    static bool start(const std::string& program, const std::vector<std::string>& args, const std::string& workingDir,
                      const Environment* env, const std::string& logFile, std::string* err);

private:
#ifdef _WIN32
    static bool startWindows(const std::string& program, const std::vector<std::string>& args,
                             const std::string& workingDir, EnvBlock& env, std::string* err);
#else
    static bool startPosix(const std::string& program, const std::vector<std::string>& args,
                           const std::string& workingDir, EnvBlock& env, const std::string& logFile, std::string* err);
    static void addActions(posix_spawn_file_actions_t* fa, const std::string& workingDir, const std::string& logFile);
    static short spawnFlags(const std::string& logFile);
    static void reapLater(pid_t pid);
#endif
};

} // namespace updraft::base
