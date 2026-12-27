// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptRunnerFakeTarget.h                                                            |
// | Description: The agent as the script runner tests see it: refuses a script or notes that one     |
// |              started.                                                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/CommandTarget.h"

#include <cmath>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;

class ScriptRunnerFakeTarget : public CommandTarget
{
public:
    std::string refusal;
    bool started = false;

    void checkNow() override {}

    void setPaused(bool) override {}

    std::string deferralReason() const override { return {}; }

    std::vector<std::string> productNames() const override { return {}; }

    void acceptLicense(const std::string&, const std::string&) override {}

    bool install(const std::string&, const std::string&) override { return false; }

    bool rollback(const std::string&, const std::string&) override { return false; }

    std::string scriptRefusal(const fleet::Script&) const override { return refusal; }

    bool startScript(const fleet::Command&) override
    {
        started = true;
        return true;
    }

    JobAnswer job;
    fleet::JobControl asked;

    JobAnswer controlJob(const fleet::Command& c) override
    {
        asked = c.job;
        return job;
    }
};
