// +--------------------------------------------------------------------------------------------------+
// | File:        Detached.h                                                                          |
// | Description: Starts a program that goes on running by itself after this one has ended.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Environment.h"

#include <cstdlib>

namespace updraft::base
{

class Detached
{
public:
    static bool start(const std::string& program, const std::vector<std::string>& args, const std::string& workingDir,
                      const Environment* env, const std::string& logFile, std::string* err);
};

} // namespace updraft::base
