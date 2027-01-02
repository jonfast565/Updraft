// +--------------------------------------------------------------------------------------------------+
// | File:        BuildFolder.h                                                                       |
// | Description: What a file operation that no person approved may do on a machine: send into the    |
// |              one folder its owner named for that (automation.build_folder), and get out of it.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Command.h"
#include "updraft/fleet/Export.h"
#include "updraft/model/Trust.h"

#include <string>

namespace updraft::fleet
{

// What a file operation that no person approved may do on a machine: send into the one folder its owner named for that
// (automation.build_folder), and get out of it. For a person's own there is no such limit.
class UPDRAFT_FLEET_EXPORT BuildFolder
{
public:
    // "" or why not: build-folder-off, build-folder. `within` becomes the folder it has to stay in, "" = no such limit;
    // whoever carries it out holds it to that (files::Operation::within).
    static std::string refusal(const Trust& trust, const Command& c, const std::string& folder, std::string* within);
};

} // namespace updraft::fleet
