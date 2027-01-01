// +--------------------------------------------------------------------------------------------------+
// | File:        FindCommand.h                                                                       |
// | Description: updraftctl fleet find: the fleet servers on this network, and where the one with    |
// |              this address is now.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"
#include "updraft/fleet_find/FleetFinder.h"

#include <ostream>
#include <string>
#include <vector>

// updraftctl fleet find: the fleet servers on this network, and where the one with this address is now.
class FindCommand
{
public:
    static int run(const std::vector<std::string>& args);
    static int run(const std::vector<std::string>& args, updraft::fleet_find::FleetFinder& finder, std::ostream& out,
                   std::ostream& err);
    static void goWhereFound(); // once, before the first request

private:
    static int list(updraft::fleet_find::FleetFinder& finder, bool json, std::ostream& out);
    static int seek(updraft::fleet_find::FleetFinder& finder, const std::string& server, std::ostream& out,
                    std::ostream& err);
};
