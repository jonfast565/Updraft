// +--------------------------------------------------------------------------------------------------+
// | File:        FileFetcherFakeTarget.h                                                             |
// | Description: The agent as the file fetching tests see it: refuses a download or notes that one   |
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

class FileFetcherFakeTarget : public BackgroundCommand
{
public:
    std::string why = "downloads-off";
    bool started = false;
    bool behind = false;

    std::vector<fleet::CommandAction> actions() const override { return { fleet::CommandAction::Fetch }; }

private:
    std::string refusal(const CommandOrder&) const override { return why; }

    bool start(const CommandOrder&) override { return started = true; }

    bool waits(const std::string&) const override { return behind; }
};
