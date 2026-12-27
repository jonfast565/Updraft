// +--------------------------------------------------------------------------------------------------+
// | File:        Permissions.h                                                                       |
// | Description: What this desktop can do now, for whom it runs as.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/desk/Export.h"

#include <string>

namespace updraft::desk
{

// What this desktop can do now, for whom it runs as. An empty reason means it is possible.
struct Permissions
{
    // why not: "unsupported...", in words for the person
    std::string view;
    std::string control;
    bool canAsk = true;      // open() can still get the system to ask the person
    bool localInput = false; // the person's own mouse and keyboard use can be told from ours
};

} // namespace updraft::desk
