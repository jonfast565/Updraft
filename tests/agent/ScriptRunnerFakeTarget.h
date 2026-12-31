// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptRunnerFakeTarget.h                                                            |
// | Description: The agent as the script runner tests see it: refuses a script or notes that one     |
// |              started.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/BackgroundCommand.h"

#include <cmath>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;

class ScriptRunnerFakeTarget : public BackgroundCommand
{
public:
    std::string why;
    bool started = false;

    std::vector<fleet::CommandAction> actions() const override { return { fleet::CommandAction::RunScript }; }

private:
    std::string refusal(const CommandOrder&) const override { return why; }

    bool start(const CommandOrder&) override { return started = true; }
};
