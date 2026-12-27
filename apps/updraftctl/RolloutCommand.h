// +--------------------------------------------------------------------------------------------------+
// | File:        RolloutCommand.h                                                                    |
// | Description: updraftctl fleet rollout create|edit|list|show|advance|recall|delete: staged        |
// |              rollouts from the command line.                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/CommandLine.h"

#include <string>
#include <vector>

// updraftctl fleet rollout create|edit|list|show|advance|recall|delete: staged rollouts from the command line. The
// plans are the console's own (publish::PlanStore), and rollout::Judge says what may happen. `advance` signs one ring
// at a time.
class RolloutCommand
{
public:
    static int run(const std::vector<std::string>& args); // the arguments after "fleet rollout"

private:
    static updraft::base::CommandLine options();
};
