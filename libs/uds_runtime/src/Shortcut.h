// +--------------------------------------------------------------------------------------------------+
// | File:        Shortcut.h                                                                          |
// | Description: The class Shortcut                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds/OpArgs.h"
#include "updraft/uds/OpEnv.h"

namespace updraft::uds
{

struct Shortcut
{
    std::string path;
    std::string target;
    std::string args;
    std::string icon;
    std::string desc;
    std::string workDir;
    std::vector<std::string> argv; // target, then the split arguments

    static Shortcut of(const OpEnv& env, const OpArgs& a);

    bool hasControlChars() const;
};

} // namespace updraft::uds
