// +--------------------------------------------------------------------------------------------------+
// | File:        FleetCommand.h                                                                      |
// | Description: updraftctl fleet status|machines|compliance|push|rules|login: the fleet server's    |
// |              admin API from the command line.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "fleet/FleetVerb.h"
#include "updraft/base/CommandLine.h"

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// updraftctl fleet status|machines|compliance|push|rules|login: the fleet server's admin API from the command line.
class FleetCommand
{
public:
    static int run(const std::vector<std::string>& args); // the arguments after "fleet"

private:
    using Command = int (*)(const std::vector<std::string>&);

    static updraft::base::CommandLine options();

    static const std::map<std::string, Command>& commands(); // the verbs with a class of their own
    using MakeVerb = std::unique_ptr<FleetVerb> (*)(const updraft::base::CommandLine&);

    static const std::map<std::string, MakeVerb>& verbs(); // those that take the options above and ask one server

    template <class Verb>
    static std::unique_ptr<FleetVerb> make(const updraft::base::CommandLine& line)
    {
        return std::make_unique<Verb>(line);
    }

    // The exit code of a verb that has a class of its own; none when it is one of this server's plain ones.
    static std::optional<int> runOther(const std::vector<std::string>& args);
    static int runVerb(updraft::base::CommandLine& line);
    static std::string completeMachines(updraft::base::CommandLine* line); // "", or why it stops here
};
