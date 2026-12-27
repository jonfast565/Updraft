// +--------------------------------------------------------------------------------------------------+
// | File:        Leftovers.h                                                                         |
// | Description: The version before had files this one has not.                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Ground.h"
#include "Installed.h"

#include <set>

namespace updraft::legacy
{

// The version before had files this one has not. Only what came from a package and was not changed since goes: anything
// else may be somebody's work.
class Leftovers
{
public:
    Leftovers(const Ground& ground, const std::set<Installed>& before, std::set<Installed>* now);

    std::vector<std::string> files;
    std::vector<std::string> folders;
};

} // namespace updraft::legacy
