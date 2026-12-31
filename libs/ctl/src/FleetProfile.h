// +--------------------------------------------------------------------------------------------------+
// | File:        FleetProfile.h                                                                      |
// | Description: What `updraftctl fleet` need not be told each time: which fleet server.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"

#include <optional>
#include <string>
#include <vector>

// What `updraftctl fleet` need not be told each time: which fleet server. --server, else $UPDRAFT_FLEET_SERVER, else
// the one last signed in to, kept in a file next to the console's. Never a token: those are in the system's secret
// store.
class FleetProfile
{
public:
    static std::string file(); // $UPDRAFT_FLEET_PROFILE, else in the user's data folder
    static std::string server(const std::string& file);
    static bool remember(const std::string& file, const std::string& server);
    static void forget(const std::string& file, const std::string& server); // when it is the one kept

    // What every verb that asks a server begins with: reads the arguments, answers --help with `text`, knows the
    // server. The exit code when it ends there.
    static std::optional<int> begin(updraft::base::CommandLine* line, const std::vector<std::string>& args,
                                    const char* text);
    // Fills in --server when it was not given, and says on stderr which one is used.
    static void fill(updraft::base::CommandLine* p);

private:
    static std::string env(const char* name);
    static bool usable(const std::string& server);
};
